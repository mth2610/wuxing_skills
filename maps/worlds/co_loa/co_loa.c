// maps/worlds/co_loa/co_loa.c
// Thành Cổ Loa (Đông Anh, Hà Nội) — Three Concentric Earthen Ramparts, Moats,
// Đầm Cả, Hoàng Giang, Giếng Ngọc, Đền Thượng, Đình Ngự Triều Di Quy, Am Mỵ Châu,
// Mạch Tràng, Cầu Vực & Ch.II Story Craft Zones (Sơn Hà Dị Truyện v1.3).
// Horizontal compression varies by ring. Buildings and objects use metres.
// Built entirely on reusable maps/toolkit/ primitives (map_earthwork, map_village_kit,
// map_imperial_kit, map_zone_data, map_patch_vfs, map_foliage_grid).
// Note: Fictional mechanism workshop (CO_LOA_MECHANISM_WORKSHOP) is clearly separated
// from real heritage monuments; wall profiles/timber gate portals are inferred
// reconstructions consistent with Nam C. Kim & Vietnam Institute of Archaeology surveys.

#include "maps/worlds/co_loa/co_loa.h"

#include "environment/env_shadow.h"
#include "environment/environment_system.h"
#include "maps/map_manager.h"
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
#include <string.h>

#define CL_PLAIN_Y       2.40f
#define CL_WATER_Y       1.25f
#define CL_CORE_MIN_X  (-300.0f)
#define CL_CORE_MAX_X   (300.0f)
#define CL_CORE_MIN_Z  (-260.0f)
#define CL_CORE_MAX_Z   (300.0f)
#define CL_CORE_STEP     2.5f
#define CL_TILE_CELLS    40
#define CL_MAX_TILES     96
#define CL_MAX_SOLIDS    192
#define CL_SKIRT_EXT     820.0f

// ============================================================================
// Hệ Kim (Metal) Archaeological Earthen Rampart Style ("thành đất không phải thành kim loại")
// Cool slate-granite toe, warm red-brown tamped soil, autumn olive-ochre shoulders, aged bronze trim.
// ============================================================================
static const MapEarthworkStyle kCoLoaEarthworkStyle = {
    .stoneCol    = {154, 160, 166, 255},
    .ramCol      = {218, 159, 115, 255},
    .sherdCol    = {162, 138, 122, 255},
    .crestCol    = {188, 182, 166, 255},
    .turfOuter   = {140, 153, 94, 255},
    .turfInner   = {137, 152, 98, 255},
    .bastionCap  = {156, 148, 114, 255},
    .timberDark  = { 62,  52,  44, 255},
    .timberLight = {108,  92,  74, 255},
    .cheekEarth  = {207, 156, 118, 255},
    .bronzeTrim  = true,
};

// ============================================================================
// Archaeological Three-Ring Earthen Rampart Blueprint (CW winding -> outSign=+1)
// ============================================================================

// Thành Nội — Inner rectangular enclosure (108 x 84 m, 1 main South gate)
static const Vector2 kInnerPts[] = {
    {-54.0f, -48.0f}, {54.0f, -48.0f}, {54.0f, 36.0f}, {-54.0f, 36.0f},
};
static const MapEarthworkGate kInnerGates[] = {
    {.edgeIndex = 2, .tCenter = 0.50f, .clearWidth = 9.0f,
     .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 5.4f, .bridgeRise = 0.42f},
};
static const MapEarthworkRing kInnerRing = {
    .points = kInnerPts, .pointCount = 4, .closed = true, .outwardSign = 1.0f,
    .height = 5.0f, .crestWidth = 5.6f, .outerSlopeWidth = 3.6f, .innerSlopeWidth = 7.2f,
    .footStoneHeight = 0.85f, .moatOffset = 1.6f, .moatWidth = 10.5f, .moatDepth = 3.1f,
    .undulationAmp = 0.16f,
    .gates = kInnerGates, .gateCount = 1,
    .bastions = NULL, .bastionCount = 0,
    .seed = 101u,
    .style = &kCoLoaEarthworkStyle,
};

// Thành Trung — Irregular "snail-shell" middle ring (5 gates + 6 flanking bastions)
static const Vector2 kMiddlePts[] = {
    {-112.0f, -102.0f}, {-14.0f, -124.0f}, {84.0f, -112.0f}, {138.0f, -52.0f},
    {142.0f,   38.0f},  {102.0f,  108.0f}, {-62.0f, 116.0f}, {-128.0f, 74.0f},
    {-146.0f, -12.0f},  {-136.0f, -66.0f},
};
static const MapEarthworkGate kMiddleGates[] = {
    {.edgeIndex = 5, .tCenter = 0.62f, .clearWidth = 11.0f, .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 5.8f, .bridgeRise = 0.46f}, // Cửa Nam
    {.edgeIndex = 0, .tCenter = 0.50f, .clearWidth = 8.5f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.6f, .bridgeRise = 0.40f}, // Cửa Bắc
    {.edgeIndex = 3, .tCenter = 0.62f, .clearWidth = 9.0f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.8f, .bridgeRise = 0.42f}, // Cửa Đông -> Đầm Cả
    {.edgeIndex = 8, .tCenter = 0.50f, .clearWidth = 8.0f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.4f, .bridgeRise = 0.38f}, // Cửa Tây Bắc
    {.edgeIndex = 6, .tCenter = 0.50f, .clearWidth = 8.5f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.6f, .bridgeRise = 0.40f}, // Cửa Tây Nam
};
static const MapEarthworkBastion kMiddleBastions[] = {
    {.edgeIndex = 5, .tCenter = 0.45f, .width = 14.0f, .projection = 7.2f, .extraHeight = 0.90f},
    {.edgeIndex = 5, .tCenter = 0.78f, .width = 14.0f, .projection = 7.2f, .extraHeight = 0.85f},
    {.edgeIndex = 3, .tCenter = 0.35f, .width = 13.0f, .projection = 6.5f, .extraHeight = 0.80f},
    {.edgeIndex = 0, .tCenter = 0.25f, .width = 13.0f, .projection = 6.0f, .extraHeight = 0.70f},
    {.edgeIndex = 7, .tCenter = 0.50f, .width = 12.0f, .projection = 6.0f, .extraHeight = 0.75f},
    {.edgeIndex = 2, .tCenter = 0.50f, .width = 13.0f, .projection = 6.5f, .extraHeight = 0.75f},
};
static const MapEarthworkRing kMiddleRing = {
    .points = kMiddlePts, .pointCount = 10, .closed = true, .outwardSign = 1.0f,
    .height = 7.4f, .crestWidth = 6.2f, .outerSlopeWidth = 4.4f, .innerSlopeWidth = 10.2f,
    .footStoneHeight = 1.05f, .moatOffset = 2.0f, .moatWidth = 14.0f, .moatDepth = 3.2f,
    .undulationAmp = 0.28f,
    .gates = kMiddleGates, .gateCount = 5,
    .bastions = kMiddleBastions, .bastionCount = 6,
    .seed = 202u,
    .style = &kCoLoaEarthworkStyle,
};

// Thành Ngoại — Broad outer earthen rampart hugging mounds & Hoàng Giang river
static const Vector2 kOuterPts[] = {
    {-196.0f, -162.0f}, {-24.0f, -206.0f}, {154.0f, -182.0f}, {248.0f, -98.0f},
    {262.0f,   42.0f},  {216.0f,  156.0f}, {92.0f,  178.0f},  {-88.0f, 178.0f},
    {-214.0f,  128.0f}, {-244.0f, -22.0f},
};
static const MapEarthworkGate kOuterGates[] = {
    {.edgeIndex = 6, .tCenter = 0.50f, .clearWidth = 12.0f, .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 6.0f, .bridgeRise = 0.44f}, // Cửa Nam Ngoại / Cầu Vực
    {.edgeIndex = 3, .tCenter = 0.72f, .clearWidth = 9.0f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.8f, .bridgeRise = 0.40f}, // Cửa Đông Ngoại
    {.edgeIndex = 0, .tCenter = 0.50f, .clearWidth = 8.5f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.6f, .bridgeRise = 0.38f}, // Cửa Bắc Ngoại
    {.edgeIndex = 8, .tCenter = 0.50f, .clearWidth = 8.5f,  .hasMoatBridge = true, .hasTimberPortal = true, .bridgeWidth = 4.6f, .bridgeRise = 0.38f}, // Cửa Tây Ngoại
};
static const MapEarthworkBastion kOuterBastions[] = {
    {.edgeIndex = 6, .tCenter = 0.25f, .width = 14.0f, .projection = 6.5f, .extraHeight = 0.75f},
    {.edgeIndex = 6, .tCenter = 0.75f, .width = 14.0f, .projection = 6.5f, .extraHeight = 0.75f},
    {.edgeIndex = 4, .tCenter = 0.50f, .width = 13.0f, .projection = 6.0f, .extraHeight = 0.70f},
    {.edgeIndex = 1, .tCenter = 0.50f, .width = 13.0f, .projection = 5.5f, .extraHeight = 0.65f},
    {.edgeIndex = 8, .tCenter = 0.28f, .width = 12.0f, .projection = 5.5f, .extraHeight = 0.60f},
};
static const MapEarthworkRing kOuterRing = {
    .points = kOuterPts, .pointCount = 10, .closed = true, .outwardSign = 1.0f,
    .height = 4.2f, .crestWidth = 4.8f, .outerSlopeWidth = 3.2f, .innerSlopeWidth = 7.4f,
    .footStoneHeight = 0.75f, .moatOffset = 2.0f, .moatWidth = 14.5f, .moatDepth = 2.9f,
    .undulationAmp = 0.24f,
    .gates = kOuterGates, .gateCount = 4,
    .bastions = kOuterBastions, .bastionCount = 5,
    .seed = 303u,
    .style = &kCoLoaEarthworkStyle,
};

static const MapEarthworkRing *const kAllRings[3] = {&kInnerRing, &kMiddleRing, &kOuterRing};

// Bridges (Cầu Vực crossing Hoàng Giang south of Cửa Nam Ngoại)
static const Vector3 kCauVucStart = {2.0f, CL_PLAIN_Y, 224.0f};
static const Vector3 kCauVucEnd   = {2.0f, CL_PLAIN_Y, 260.0f};

// Axial & craft road network (stops cleanly outside courtyards, stairs & moat bridges!)
static const MapSurfacePathSegment kRoads[] = {
    // South axial approach (Cầu Vực -> Cửa Nam Ngoại -> Cửa Nam Trung -> Cửa Nam Nội -> Giếng Ngọc quay)
    {{2.0f, 204.0f},  {2.0f, 223.5f}, 2.9f},
    {{2.0f, 260.5f},  {2.0f, 290.0f}, 2.9f},
    {{1.55f,138.5f},  {2.0f, 178.0f}, 2.8f},
    {{0.0f,  56.5f},  {0.32f,113.0f}, 2.6f},
    {{0.0f,  18.5f},  {0.0f,  34.0f}, 2.4f},
    // Inner courtyard links (around Giếng Ngọc pond to Đền Thượng stairs & Đình)
    {{-11.5f, 13.0f}, {-11.5f, -10.0f}, 1.5f},
    {{-11.5f, -10.0f}, {-3.0f, -12.5f}, 1.5f},
    {{11.5f,  13.0f}, {22.0f,  -4.0f},  1.6f},
    // Western casting court and river landing.
    {{-11.5f,  2.0f}, {-29.0f,  2.0f}, 1.55f},
    {{-18.5f,  2.0f}, {-23.5f,  9.0f}, 1.30f},
    {{  2.0f,214.0f}, {-12.0f,215.5f}, 1.65f},
    // Craft-ward spurs inside Thành Trung (Foundry & Fictional Mechanism Workshop)
    {{0.0f,  68.0f},  {-68.0f, 62.0f}, 1.9f},
    {{-68.0f, 62.0f}, {-84.0f, 18.0f}, 1.7f},
    {{-84.0f, 18.0f}, {-89.0f, -15.2f}, 1.7f},
    // East ward road toward Đầm Cả & Mạch Tràng
    {{2.0f, 148.0f},  {121.0f, 138.0f}, 2.1f},
    {{2.0f, 214.0f},  {24.0f,  216.0f}, 2.4f},
};

// Flooded rice paddy layout south-west outside Thành Ngoại
static const MapPaddyLayout kWestPaddy = {
    .minX = -265.0f, .maxX = -177.0f, .minZ = 173.0f, .maxZ = 215.0f,
    .fieldWidth = 22.0f, .fieldDepth = 14.0f,
    .floorY = 1.05f, .waterY = CL_WATER_Y,
    .rowSpacing = 0.85f, .colSpacing = 0.85f, .seed = 7711u,
};

// ============================================================================
// Lighting Phases (default: crisp cool autumn/dry-season Hệ Kim daylight)
// ============================================================================

static const MapLightingPhase kCoLoaLighting[3] = {
    // 0: Cool autumn morning (default — metallic slate-silver sky/stone vs dry golden-ochre earth)
    {
        .sky = {176, 192, 206, 255}, .propTint = {248, 244, 232, 255},
        .ambient = {158, 170, 184, 255}, .sun = {248, 240, 220, 255},
        .sunDirection = {0.68f, -0.44f, -0.58f}, .direct = 1.12f,
        .fogNear = 118.0f, .fogFar = 540.0f, .fogDensity = 0.0024f, .fogCoverage = 0.30f,
        .post = {.enabled = true, .exposure = 1.08f, .contrast = 1.06f, .saturation = 1.02f,
                 .bloomIntensity = 0.14f, .bloomThreshold = 1.26f, .bloomKnee = 0.36f, .bloomScatter = 0.50f,
                 .hueRestore = 0.16f, .highlightProtection = 0.56f, .gtaoStrength = 0.56f,
                 .shadowTint = {0.89f, 0.93f, 1.05f}, .highlightTint = {1.06f, 1.02f, 0.95f}, .gtaoTint = {0.68f, 0.70f, 0.70f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.48f, .cloud = 0.32f, .mist = 0.58f,
    },
    // 1: Dusk (cool pewter-horizon fading against bronze ember glow)
    {
        .sky = {172, 146, 138, 255}, .propTint = {234, 206, 184, 255},
        .ambient = {128, 128, 148, 255}, .sun = {248, 186, 136, 255},
        .sunDirection = {-0.76f, -0.30f, -0.58f}, .direct = 1.00f,
        .fogNear = 96.0f, .fogFar = 470.0f, .fogDensity = 0.0032f, .fogCoverage = 0.38f,
        .post = {.enabled = true, .exposure = 1.02f, .contrast = 1.09f, .saturation = 0.90f,
                 .bloomIntensity = 0.18f, .bloomThreshold = 1.18f, .bloomKnee = 0.38f, .bloomScatter = 0.56f,
                 .hueRestore = 0.18f, .highlightProtection = 0.54f, .gtaoStrength = 0.56f,
                 .shadowTint = {0.88f, 0.90f, 1.06f}, .highlightTint = {1.08f, 0.98f, 0.88f}, .gtaoTint = {0.66f, 0.66f, 0.68f}},
        .night = 0.25f, .moonOcclusion = 0.2f, .godRay = 0.70f, .cloud = 0.38f, .mist = 0.82f,
    },
    // 2: Moonlit steel-blue night
    {
        .sky = {34, 48, 72, 255}, .propTint = {132, 150, 180, 255},
        .ambient = {58, 74, 102, 255}, .sun = {182, 206, 238, 255},
        .sunDirection = {-0.46f, -0.68f, -0.56f}, .direct = 0.66f,
        .fogNear = 84.0f, .fogFar = 430.0f, .fogDensity = 0.0036f, .fogCoverage = 0.42f,
        .post = {.enabled = true, .exposure = 1.08f, .contrast = 1.08f, .saturation = 0.86f,
                 .bloomIntensity = 0.22f, .bloomThreshold = 1.08f, .bloomKnee = 0.38f, .bloomScatter = 0.58f,
                 .hueRestore = 0.16f, .highlightProtection = 0.52f, .gtaoStrength = 0.50f,
                 .shadowTint = {0.84f, 0.90f, 1.08f}, .highlightTint = {0.98f, 1.02f, 1.08f}, .gtaoTint = {0.62f, 0.66f, 0.76f}},
        .night = 1.0f, .moonOcclusion = 0.0f, .godRay = 0.24f, .cloud = 0.24f, .mist = 0.92f,
    },
};

// ============================================================================
// Runtime State
// ============================================================================

typedef struct {
    Model       model;
    BoundingBox bounds;
} ClTerrainTile;

static MapPatchVFS          s_vfs;
static MapWorldManifest     s_manifest;
static MapZoneData          s_zones[4]; // 0:thanh_noi, 1:thanh_trung, 2:mach_trang, 3:ben_hang
static int                  s_zoneLoadedCount;

static ClTerrainTile        s_tiles[CL_MAX_TILES];
static int                  s_tileCount;
static Model                s_skirt;
static Model                s_roadsModel;
static Model                s_paddyDikes;
static MapWaterSurface      s_waterSurf;
static MapMeadowSurface     s_rice;
static Texture2D            s_terrainGrain;
static MapSurfaceShader     s_terrainShader;
static MapSurfaceShader     s_staticShader;
static MapSurfaceShader     s_batchShader;
static MapSurfaceShader     s_treeShader;
static MapSurfaceShader     s_roadShader;
static MapDebrisSystem      s_roadDebris;
static MapWaterSurface      s_paddyWater;
static MapRockSystem        s_bankRocks;
static MapSkyDome           s_sky;
static MapMistSystem        s_mist;
static MapLightingController s_lighting;
static VillageScene         s_scene;
static MapTreeSystem        s_forest;
static MapLandmarkTree      s_landmarks[3];
static MapFoliageGrid       s_foliageGrid;
static MapSolidCollider     s_solidItems[CL_MAX_SOLIDS];
static MapSolidColliderSet  s_solids = {s_solidItems, 0, CL_MAX_SOLIDS};
static Vector3              s_focus;
static Camera3D             s_camera;
static bool                 s_cameraValid;
static bool                 s_ready;
static float                s_time;

// ============================================================================
// Pure Spatial Helpers
// ============================================================================

static float ClSmooth(float e0, float e1, float v)
{
    const float span = e1 - e0;
    if (fabsf(span) < 1e-6f) return v >= e1 ? 1.0f : 0.0f;
    const float t = Clamp((v - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float ClHash01(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352du;
    s ^= s >> 15; s *= 0x846ca68bu;
    s ^= s >> 16;
    return (float)(s & 0x00ffffffu) * (1.0f / 16777216.0f);
}

static float ClPointSegDist(Vector2 p, Vector2 a, Vector2 b)
{
    const float ex = b.x - a.x, ez = b.y - a.y;
    const float l2 = ex * ex + ez * ez;
    const float t = (l2 > 1e-6f) ? Clamp(((p.x - a.x) * ex + (p.y - a.y) * ez) / l2, 0.0f, 1.0f) : 0.0f;
    return hypotf(p.x - (a.x + ex * t), p.y - (a.y + ez * t));
}

static float ClHoangGiangCenterZ(float x)
{
    return 242.0f + 5.0f * sinf(x * 0.010f);
}

static float ClHoangGiangMask(float x, float z)
{
    const float d = fabsf(z - ClHoangGiangCenterZ(x));
    return 1.0f - ClSmooth(11.5f, 17.0f, d);
}

static float ClDamCaMask(float x, float z)
{
    // Organic curved natural reservoir (Đầm Cả) linked smoothly toward Thành Trung east moat.
    const float ang = atan2f(z - 8.0f, x - 198.0f);
    const float warp = 1.0f + 0.14f * sinf(ang * 3.0f + 0.6f) + 0.08f * cosf(ang * 5.0f - 0.9f);
    const float rx = (x - 198.0f) / (34.0f * warp);
    const float rz = (z - 8.0f) / (60.0f * warp);
    const float dist = hypotf(rx, rz);
    float mask = 1.0f - ClSmooth(0.76f, 1.06f, dist);
    // Keep the stone harbor quay at (164..174, -4..14) dry right off the East Gate bridge.
    const float quayX = ClSmooth(161.0f, 165.0f, x) * (1.0f - ClSmooth(173.0f, 176.5f, x));
    const float quayZ = ClSmooth(-5.0f, -1.0f, z) * (1.0f - ClSmooth(13.0f, 17.0f, z));
    mask *= (1.0f - quayX * quayZ);
    return mask;
}

static float ClGiengNgocPondMask(float x, float z)
{
    // Keep z <= 13.15 and r <= 10.6 submerged so coarse 2.5 m grid never peeks inside the 10.2 m stone curb.
    if (z >= 13.15f) return 0.0f;
    const float r = hypotf(x, z - 13.0f);
    const float rim = 1.0f - ClSmooth(10.0f, 10.6f, r);
    return rim;
}

static float ClBaseAlluvialY(float x, float z, void *ctx)
{
    (void)ctx;
    float y = CL_PLAIN_Y;
    // Gentle distant Red River Delta foothills (Sóc Sơn / Tam Đảo silhouette to N/NW)
    const float dist = hypotf(x, z);
    if (dist > 360.0f) {
        const float northWeight = ClSmooth(40.0f, -240.0f, z);
        const float ring = ClSmooth(360.0f, 640.0f, dist);
        const float hills = 22.0f + 16.0f * sinf(x * 0.0085f + 0.7f) +
                            10.0f * cosf(z * 0.011f - x * 0.005f) +
                            6.0f * sinf((x + z) * 0.019f);
        y += hills * ring * (0.20f + 0.80f * northWeight);
    }
    return y;
}

static float ClTerrainBedY(float x, float z)
{
    float y = ClBaseAlluvialY(x, z, NULL);
    // Subtle natural alluvial mounds ("gò đống tự nhiên") outside main citadel core.
    const float moundAmp = ClSmooth(58.0f, 120.0f, hypotf(x, z)) * (1.0f - ClSmooth(280.0f, 360.0f, hypotf(x, z)));
    y += moundAmp * 0.48f * (sinf(x * 0.032f + z * 0.024f) * cosf(z * 0.028f - x * 0.018f));

    for (int i = 0; i < s_zoneLoadedCount; ++i)
        y = MapZoneData_ApplyHeightStamps(&s_zones[i], x, z, y);

    // Flooded rice paddy basin outside SW Thành Ngoại.
    const float paddyMask = MapPaddyLayout_BasinMask(&kWestPaddy, x, z, 3.5f);
    if (paddyMask > 0.0f) y = Lerp(y, kWestPaddy.floorY, paddyMask);

    // Excavate Hoàng Giang river, Đầm Cả reservoir, and Giếng Ngọc pond basin.
    const float hg = ClHoangGiangMask(x, z);
    if (hg > 0.0f) y = Lerp(y, -1.15f, hg);
    const float dc = ClDamCaMask(x, z);
    if (dc > 0.0f) y = Lerp(y, -1.05f, dc);
    const float gn = ClGiengNgocPondMask(x, z);
    if (gn > 0.0f) y = Lerp(y, 0.15f, gn);

    // Apply three concentric earthen rampart + moat profiles from toolkit!
    for (int i = 0; i < 3; ++i) {
        y = MapEarthwork_ShapeTerrain(kAllRings[i], x, z, y);
    }
    return y;
}

static float ClTerrainBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    return ClTerrainBedY(x, z);
}

// The rice basin has its own water patch. Avoid two surfaces at the same height.
static float ClChannelBed(float x, float z, void *ctx)
{
    if (MapPaddyLayout_BasinMask(&kWestPaddy, x, z, 3.5f) > 0) return CL_PLAIN_Y;
    return ClTerrainBedCb(x, z, ctx);
}

static float ClRoadClearance(float x, float z)
{
    const Vector2 p = {x, z};
    float best = 1.0e9f;
    for (size_t i = 0; i < sizeof(kRoads) / sizeof(kRoads[0]); ++i) {
        best = fminf(best, ClPointSegDist(p, kRoads[i].a, kRoads[i].b) - kRoads[i].halfWidth);
    }
    return best;
}

static float ClRoadClearanceCb(float x, float z, void *ctx)
{
    (void)ctx;
    return ClRoadClearance(x, z);
}

static float ClWalkHeight(float x, float z)
{
    // 1. Check Cầu Vực timber bridge over Hoàng Giang.
    const MapBridge cauVuc = MapBridge_Foot(kCauVucStart, kCauVucEnd, 5.2f, 0.55f);
    Vector3 bp;
    if (MapBridge_Sample(&cauVuc, x, z, &bp, NULL)) return bp.y;

    // 2. Check every gate moat bridge across all three concentric ramparts.
    for (int r = 0; r < 3; ++r) {
        for (int g = 0; g < kAllRings[r]->gateCount; ++g) {
            MapBridge br;
            if (MapEarthwork_GetGateBridge(kAllRings[r], g, CL_PLAIN_Y, &br) &&
                MapBridge_Sample(&br, x, z, &bp, NULL)) {
                return bp.y;
            }
        }
    }

    // 3. Check finished earthen rampart crest & gentle inner/outer slopes.
    for (int r = 0; r < 3; ++r) {
        float ry;
        if (MapEarthwork_SampleWalkHeight(kAllRings[r], x, z, CL_PLAIN_Y, &ry)) return ry;
    }

    // Finished surfaces over the excavated bed, matching the VillageKit slabs.
    if (fabsf(x) <= 1.275f && z >= 10.726f && z <= 13.29f) return CL_PLAIN_Y + .23f;
    float bed = ClTerrainBedY(x, z);
    if ((fabsf(x-42) <= 1.175f && z >= 225.8f && z <= 235.7f) ||
        (fabsf(z-5) <= 1.175f && x >= 173.8f && x <= 186.2f))
        return fmaxf(bed, CL_WATER_Y + .56f);
    return bed;
}

static float ClWalkHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return ClWalkHeight(x, z);
}

static bool ClIsFoliageExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    if (ClTerrainBedY(x, z) < CL_WATER_Y + 0.25f) return true;
    if (ClRoadClearance(x, z) < 0.8f) return true;
    if (MapPaddyLayout_BasinMask(&kWestPaddy, x, z, 1.0f) > 0.1f) return true;
    for (int r = 0; r < 3; ++r) {
        if (MapEarthwork_IsFoliageExcluded(kAllRings[r], x, z, 0.8f)) return true;
    }
    for (int i = 0; i < s_zoneLoadedCount; ++i) {
        if (MapZoneData_IsFoliageExcluded(&s_zones[i], x, z)) return true;
    }
    // Keep Đền Thượng terrace, Giếng Ngọc court, harbor quay, wharf & Mạch Tràng plaza clear.
    if (fabsf(x) < 15.0f && z > -35.0f && z < -13.0f) return true;
    if (fabsf(x) < 13.0f && z > 1.0f && z < 19.0f) return true;
    if (x > 160.0f && x < 177.0f && z > -7.0f && z < 17.0f) return true;
    if (x > 24.0f && x < 76.0f && z > 205.0f && z < 228.0f) return true;
    if (x > 124.0f && x < 168.0f && z > 120.0f && z < 152.0f) return true;
    return false;
}

static bool ClSampleGrassSurface(float x, float z, Vector3 *outPos, Vector3 *outNormal, void *ctx)
{
    (void)ctx;
    return SampleGroundSurfaceCoLoaMap(x, z, outPos, outNormal);
}

static float ClGrassDensity(float x, float z, float y, Vector3 normal, void *ctx)
{
    (void)ctx;
    (void)y;
    if (normal.y < 0.70f || ClIsFoliageExcluded(x, z, NULL)) return 0.0f;
    const float w = 0.42f + 0.35f * sinf(x * 0.07f + z * 0.05f) * cosf(z * 0.06f - x * 0.04f);
    return Clamp(w, 0.18f, 0.85f);
}

// ============================================================================
// Public Ground, Water, Anchor & Collision Hooks
// ============================================================================

float GetGroundHeightCoLoaMap(float x, float z)
{
    return ClWalkHeight(x, z);
}

bool SampleGroundSurfaceCoLoaMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    const float y = ClWalkHeight(x, z);
    if (outPosition) *outPosition = (Vector3){x, y, z};
    if (outNormal) {
        const float dx = ClWalkHeight(x + 0.6f, z) - ClWalkHeight(x - 0.6f, z);
        const float dz = ClWalkHeight(x, z + 0.6f) - ClWalkHeight(x, z - 0.6f);
        *outNormal = Vector3Normalize((Vector3){-dx, 1.2f, -dz});
    }
    return true;
}

bool GetWaterInfoCoLoaMap(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    const float bed = ClTerrainBedY(x, z);
    const float depth = CL_WATER_Y - bed;
    if (depth <= 0.02f) return false;
    if (outSurfaceY) *outSurfaceY = CL_WATER_Y;
    if (outWaterDepth) *outWaterDepth = depth;
    return true;
}

void SetWaterInteractorCoLoaMap(Vector3 position, Vector3 velocity, float radius)
{
    float surfY = 0.0f, depth = 0.0f;
    const float sub = (GetWaterInfoCoLoaMap(position.x, position.z, &surfY, &depth) && depth > 0.01f)
                          ? Clamp((surfY + 0.25f - position.y) / 0.60f, 0.0f, 1.0f)
                          : 0.0f;
    if (s_paddyWater.ready) MapProp_SetWaterInteractor(&s_paddyWater, position, velocity, radius, sub);
    if (s_waterSurf.ready)  MapProp_SetWaterInteractor(&s_waterSurf, position, velocity, radius, sub);
}

void AddWaterRippleCoLoaMap(Vector3 position, float radius, float intensity)
{
    if (s_paddyWater.ready) MapProp_AddWaterRipple(&s_paddyWater, position, radius, intensity);
    if (s_waterSurf.ready)  MapProp_AddWaterRipple(&s_waterSurf, position, radius, intensity);
}

bool CoLoa_FindAnchorById(const char *anchorId, Vector3 *outPos)
{
    if (!anchorId || !anchorId[0]) return false;
    for (int i = 0; i < s_zoneLoadedCount; ++i) {
        Vector2 xz;
        if (MapZoneData_FindAnchor(&s_zones[i], anchorId, &xz)) {
            if (outPos) *outPos = (Vector3){xz.x, ClWalkHeight(xz.x, xz.y), xz.y};
            return true;
        }
    }
    return false;
}

void CoLoa_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    MapProp_ResolveSolidCollisions(&s_solids, pos, agentRadius, stepHeight, inOutGroundY,
                                   ClWalkHeightCb, NULL);
}

// ============================================================================
// Terrain Mesh Tiling & Skirt Builders
// ============================================================================

static Color ClTerrainVertexColor(float x, float y, float z, Vector3 normal)
{
    const float grain = Clamp(0.5f + 0.22f * sinf(x * 0.06f + z * 0.04f) +
                              0.16f * cosf(z * 0.08f - x * 0.05f), 0.0f, 1.0f);
    // Dry autumn golden-ochre stubble & alluvial soil (warm earth vs cool slate-silver sky/stone/water)
    Color dryGrass = ColorLerp((Color){146, 132, 86, 255}, (Color){172, 154, 104, 255}, grain);
    const Color earthSoil = ColorLerp((Color){152, 136, 108, 255}, (Color){172, 154, 122, 255}, grain);
    const Color wetBank = (Color){96, 98, 92, 255};
    const Color hillSlate = ColorLerp((Color){96, 104, 102, 255}, (Color){124, 128, 120, 255}, grain);
    const float slope = 1.0f - normal.y;
    Color col = ColorLerp(dryGrass, earthSoil, ClSmooth(0.14f, 0.42f, slope) * 0.85f);
    // Mineral slate foothill blend on northern distant ridges
    if (y > 6.5f) col = ColorLerp(col, hillSlate, ClSmooth(6.5f, 18.0f, y) * 0.72f);
    // Damp mineral silt moat & riverbank transitions
    if (y < CL_WATER_Y + 0.65f) {
        col = ColorLerp(wetBank, col, ClSmooth(CL_WATER_Y - 0.1f, CL_WATER_Y + 0.65f, y));
    }
    // Compacted mineral buff earth under courtyard/road approaches
    const float road = 1.0f - ClSmooth(-0.4f, 1.2f, ClRoadClearance(x, z));
    col = ColorLerp(col, (Color){154, 148, 132, 255}, road * 0.72f);
    return col;
}

static Model ClBuildTerrainGridModel(float minX, float maxX, float minZ, float maxZ,
                                     int cols, int rows, bool isSkirt)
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
    const float spanX = CL_CORE_MAX_X - CL_CORE_MIN_X;
    const float spanZ = CL_CORE_MAX_Z - CL_CORE_MIN_Z;
    for (int r = 0; r < rows; ++r) {
        const float z = Lerp(minZ, maxZ, (float)r / (float)(rows - 1));
        for (int c = 0; c < cols; ++c) {
            const float x = Lerp(minX, maxX, (float)c / (float)(cols - 1));
            float y = ClTerrainBedY(x, z);
            if (isSkirt && x > CL_CORE_MIN_X + 18.0f && x < CL_CORE_MAX_X - 18.0f &&
                z > CL_CORE_MIN_Z + 18.0f && z < CL_CORE_MAX_Z - 18.0f) {
                y = -12.0f; // Keep outer skirt strictly below carved ponds, moats & rivers!
            }
            const float dx = ClTerrainBedY(x + 0.9f, z) - ClTerrainBedY(x - 0.9f, z);
            const float dz = ClTerrainBedY(x, z + 0.9f) - ClTerrainBedY(x, z - 0.9f);
            const Vector3 n = Vector3Normalize((Vector3){-dx, 1.8f, -dz});
            const Color col = ClTerrainVertexColor(x, y, z, n);
            const int i = r * cols + c;
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = y;
            mesh.vertices[i * 3 + 2] = z;
            mesh.texcoords[i * 2] = Clamp((x - CL_CORE_MIN_X) / spanX, 0.0f, 1.0f);
            mesh.texcoords[i * 2 + 1] = Clamp((z - CL_CORE_MIN_Z) / spanZ, 0.0f, 1.0f);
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

static void ClBuildTerrain(void)
{
    s_tileCount = 0;
    const int totalCols = (int)((CL_CORE_MAX_X - CL_CORE_MIN_X) / CL_CORE_STEP) + 1;
    const int totalRows = (int)((CL_CORE_MAX_Z - CL_CORE_MIN_Z) / CL_CORE_STEP) + 1;
    for (int r = 0; r < totalRows - 1 && s_tileCount < CL_MAX_TILES; r += CL_TILE_CELLS) {
        const int r1 = (r + CL_TILE_CELLS < totalRows - 1) ? (r + CL_TILE_CELLS) : (totalRows - 1);
        for (int c = 0; c < totalCols - 1 && s_tileCount < CL_MAX_TILES; c += CL_TILE_CELLS) {
            const int c1 = (c + CL_TILE_CELLS < totalCols - 1) ? (c + CL_TILE_CELLS) : (totalCols - 1);
            const float x0 = CL_CORE_MIN_X + c * CL_CORE_STEP;
            const float x1 = CL_CORE_MIN_X + c1 * CL_CORE_STEP;
            const float z0 = CL_CORE_MIN_Z + r * CL_CORE_STEP;
            const float z1 = CL_CORE_MIN_Z + r1 * CL_CORE_STEP;
            Model m = ClBuildTerrainGridModel(x0, x1, z0, z1, (c1 - c) + 1, (r1 - r) + 1, false);
            if (m.meshCount > 0) {
                s_tiles[s_tileCount++] = (ClTerrainTile){
                    .model = m,
                    .bounds = GetMeshBoundingBox(m.meshes[0]),
                };
            }
        }
    }
    // Outer delta horizon skirt (dropped strictly below core interior so ponds/moats show cleanly).
    s_skirt = ClBuildTerrainGridModel(-CL_SKIRT_EXT, CL_SKIRT_EXT, -CL_SKIRT_EXT, CL_SKIRT_EXT, 65, 65, true);
}

// ============================================================================
// VillageScene Architectural Builders (all on toolkit primitives)
// ============================================================================

static void ClDrawDenThuongTemple(void)
{
    // Đền Thượng (An Dương Vương Temple) — respectful elevated timber & tile shrine hall
    // sitting on the north terrace inside Thành Nội, facing South over Giếng Ngọc.
    const Vector3 base = {0.0f, 3.60f, -24.5f};
    VillageKit_DrawAncientPaving(base, 0.0f, 24.0f, 15.0f, VK_PAVING_DINH_FLAGSTONE, 1001u);
    ImperialKit_DrawDragonStairs((Vector3){0.0f, 2.40f, -12.6f}, 0.0f, 6.2f, 1.25f, 3.8f, 7);

    // Three-hall timber courtyard composition via toolkit ImperialKit primitives
    const float bays[] = {3.8f, 4.6f, 4.6f, 3.8f};
    const ImperialFrameSpec frame = {
        .widths = bays, .bays = 4, .rows = 3, .depth = 8.4f, .height = 4.0f, .radius = 0.24f,
        .doors = true, .openCenter = true, .backWall = true,
    };
    ImperialKit_DrawTimberFrame((Vector3){0.0f, 3.65f, -25.0f}, 0.0f, &frame);
    ImperialKit_DrawImperialRoof((Vector3){0.0f, 7.65f, -25.0f}, 0.0f, 19.6f, 11.4f, 3.4f, true, true);
    ImperialKit_DrawBronzeTripod((Vector3){0.0f, 3.65f, -18.5f});
    VillageKit_DrawBronzeBrazier((Vector3){-5.6f, 2.40f, -12.0f}, 0.0f, 1.15f, true, 1021u);
    VillageKit_DrawBronzeBrazier((Vector3){ 5.6f, 2.40f, -12.0f}, 0.0f, 1.15f, true, 1023u);
    VillageKit_DrawStoneLantern((Vector3){-5.8f, 3.65f, -18.0f});
    VillageKit_DrawStoneLantern((Vector3){ 5.8f, 3.65f, -18.0f});
    VillageKit_DrawFestivalFlag((Vector3){-9.8f, 3.65f, -17.5f}, 6.2f, (Color){148, 122, 74, 255}, s_time * 0.9f);
    VillageKit_DrawFestivalFlag((Vector3){ 9.8f, 3.65f, -17.5f}, 6.2f, (Color){148, 122, 74, 255}, s_time * 0.9f + 1.4f);

    // Lotus pads inside Giếng Ngọc semi-circular pond & stone altar inside Am Mỵ Châu.
    VillageKit_DrawLotusCluster((Vector3){-4.5f, CL_WATER_Y + 0.02f, 9.2f}, 2.4f, 9, 2201u);
    VillageKit_DrawLotusCluster((Vector3){ 4.5f, CL_WATER_Y + 0.02f, 9.2f}, 2.4f, 9, 2207u);
    VillageKit_DrawTexBox(VK_TEX_STONE, 19.0f, 2.55f, -20.8f, 1.3f, 0.95f, 0.72f, (Color){184, 186, 174, 255});
    VillageKit_DrawTexBox(VK_TEX_STONE, 19.0f, 3.50f, -20.8f, 0.72f, 0.92f, 0.28f, (Color){168, 172, 160, 255});
}

// Each ring lists its southern entrance first. Deck and canopy share the gate frame.
static void ClDrawSouthCanopy(const MapEarthworkRing *ring)
{
    Vector2 c, out;
    if (!MapEarthwork_GetGateFrame(ring, 0, &c, NULL, &out) || !ring->gates[0].hasTimberPortal) return;
    Vector3 deck = {c.x, MapEarthwork_GateDeckY(ring, CL_PLAIN_Y), c.y};
    VillageKit_DrawDongSonCanopy(deck, atan2f(out.x, out.y)*RAD2DEG, ring->gates[0].clearWidth);
}

static void ClDrawThanhNoiGroup(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    MapEarthwork_DrawRampart(&kInnerRing, CL_PLAIN_Y, NULL, NULL, tint);
    MapEarthwork_DrawGates(&kInnerRing, CL_PLAIN_Y, NULL, NULL, tint);
    ClDrawSouthCanopy(&kInnerRing);
    ClDrawDenThuongTemple();
    if (s_zoneLoadedCount > 0) MapZoneData_DrawProps(&s_zones[0], ClWalkHeightCb, NULL);
}

static void ClDrawThanhTrungStatic(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    MapEarthwork_DrawRampart(&kMiddleRing, CL_PLAIN_Y, NULL, NULL, tint);
    MapEarthwork_DrawGates(&kMiddleRing, CL_PLAIN_Y, NULL, NULL, tint);
    ClDrawSouthCanopy(&kMiddleRing);
    if (s_zoneLoadedCount > 1) MapZoneData_DrawProps(&s_zones[1], ClWalkHeightCb, NULL);
}

static void ClDrawThanhTrungDynamic(void *user)
{
    (void)user;
    // Slowly rotating fictional bronze gear & trigger latch in Xưởng Cơ Quan (Ch.II H8-9).
    VillageKit_DrawMechanismRigDynamic((Vector3){-94.0f, ClWalkHeight(-94.0f, -20.0f), -20.0f},
                                       0.0f, s_time, 3209u);
}

static void ClDrawThanhNgoaiStatic(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    MapEarthwork_DrawRampart(&kOuterRing, CL_PLAIN_Y, NULL, NULL, tint);
    MapEarthwork_DrawGates(&kOuterRing, CL_PLAIN_Y, NULL, NULL, tint);
    ClDrawSouthCanopy(&kOuterRing);
}

static void ClDrawMachTrangStatic(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 2) MapZoneData_DrawProps(&s_zones[2], ClWalkHeightCb, NULL);
    const float y = CL_PLAIN_Y;
    VillageKit_DrawGourdTrellis((Vector3){152.0f, y, 118.0f}, 0.0f, 5.2f, 3.0f, 2.3f, 4201u);
    VillageKit_DrawOxCart((Vector3){128.0f, y, 144.0f}, 38.0f, true);
}

static void ClDrawBenHangStatic(void *user)
{
    (void)user;
    const Color tint = s_lighting.current.propTint;
    // Cầu Vực archaeological crossing over Hoàng Giang river.
    const MapBridge cauVuc = MapBridge_Foot(kCauVucStart, kCauVucEnd, 5.2f, 0.55f);
    VillageKit_DrawBridgeDeck(&cauVuc, tint);
    // Piers into Hoàng Giang bed for Cầu Vực.
    for (int k = 1; k <= 3; ++k) {
        const float t = (float)k / 4.0f;
        const float mz = Lerp(kCauVucStart.z, kCauVucEnd.z, t);
        const float my = MapBridge_Height(&cauVuc, k * 2);
        for (int side = -1; side <= 1; side += 2) {
            VillageBake_EmitCylinderEx((Vector3){2.0f + side * 2.2f, -1.5f, mz},
                                       (Vector3){2.0f + side * 2.2f, my, mz},
                                       0.16f, 0.14f, 8, ColorTint((Color){96, 68, 48, 255}, tint));
        }
    }
    // Bến Hàng river pier on Hoàng Giang + unified Đầm Cả stone harbor quay & pier!
    VillageKit_DrawRiverPier((Vector3){42.0f, CL_PLAIN_Y, 226.0f}, 0.0f, 9.5f, CL_WATER_Y, false);
    VillageKit_DrawAncientPaving((Vector3){169.0f, CL_PLAIN_Y, 4.5f}, 0.0f, 10.5f, 16.0f, VK_PAVING_DINH_FLAGSTONE, 5211u);
    ImperialKit_DrawStoneEmbankment((Vector3){174.2f, 0.0f, -3.5f}, (Vector3){174.2f, 0.0f, 12.5f}, CL_PLAIN_Y + 0.08f, -1.2f);
    VillageKit_DrawRiverPier((Vector3){174.0f, CL_PLAIN_Y, 5.0f}, 90.0f, 12.0f, CL_WATER_Y, true);
    VillageKit_DrawHarborHoist((Vector3){172.0f, CL_PLAIN_Y, -0.5f}, 90.0f, 5.8f, 5205u);
    VillageKit_DrawSlagAndMoldHeap((Vector3){166.5f, CL_PLAIN_Y, 7.5f}, 24.0f, 5207u);
    VillageKit_DrawWoodenBarge((Vector3){190.0f, CL_WATER_Y, 16.0f}, 12.0f, 9.6f, 2.8f, CL_WATER_Y, true, 5201u);
    VillageKit_DrawLotusCluster((Vector3){204.0f, CL_WATER_Y + 0.02f, -22.0f}, 9.0f, 18, 5221u);
    VillageKit_DrawLotusCluster((Vector3){198.0f, CL_WATER_Y + 0.02f, 38.0f}, 8.0f, 16, 5227u);
    VillageKit_DrawOxCart((Vector3){32.0f, CL_PLAIN_Y, 219.0f}, -18.0f, true);
    if (s_zoneLoadedCount > 3) MapZoneData_DrawProps(&s_zones[3], ClWalkHeightCb, NULL);
}

static const VillageSceneGroup kSceneGroups[5] = {
    {{{-80.0f, -2.0f, -74.0f}, {80.0f, 16.0f, 62.0f}}, ClDrawThanhNoiGroup, NULL, NULL, {0, 4.0f, 13.0f, 0}},
    {{{-176.0f, -2.0f, -150.0f}, {176.0f, 16.0f, 148.0f}}, ClDrawThanhTrungStatic, ClDrawThanhTrungDynamic, NULL, {-82.0f, 4.0f, 60.0f, 0}},
    {{{-270.0f, -2.0f, -230.0f}, {286.0f, 14.0f, 210.0f}}, ClDrawThanhNgoaiStatic, NULL, NULL, {0, 0, 0, 0}},
    {{{112.0f, 0.0f, 110.0f}, {182.0f, 10.0f, 164.0f}}, ClDrawMachTrangStatic, NULL, NULL, {142.0f, 4.0f, 140.0f, 0}},
    {{{-26.0f, -2.0f, -12.0f}, {204.0f, 12.0f, 266.0f}}, ClDrawBenHangStatic, NULL, NULL, {42.0f, 4.0f, 216.0f, 0}},
};

static void ClSyncKitContext(bool shadowPass)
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
    ImperialKit_SetStyle(IMP_STYLE_BRONZE_AGE);
}

static void ClBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    ClSyncKitContext(shadowPass);
}

// ============================================================================
// Forest, Landmark Banyans & Sliding Meadow Grid
// ============================================================================

static bool ClSampleGroundPoint(float x, float z, Vector3 *ground)
{
    if (!ground || ClIsFoliageExcluded(x, z, NULL)) return false;
    *ground = (Vector3){x, ClTerrainBedY(x, z), z};
    return true;
}

static void ClCreateFlora(void)
{
    // Three ancient banyan landmarks framing Am Mỵ Châu (clear of roof!), Đền Thượng & Bến Hàng.
    s_landmarks[0] = MapProp_BakeLandmarkTreeLods((Vector3){12.2f, ClWalkHeight(12.2f, -24.5f), -24.5f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 0.96f, .seed = 1901u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = ClWalkHeightCb,
    });
    s_landmarks[1] = MapProp_BakeLandmarkTreeLods((Vector3){-19.5f, ClWalkHeight(-19.5f, -26.0f), -26.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.15f, .seed = 1907u,
        .barkStyle = MAP_BARK_MOSSY, .sampleGroundY = ClWalkHeightCb,
    });
    s_landmarks[2] = MapProp_BakeLandmarkTreeLods((Vector3){20.5f, ClWalkHeight(20.5f, 224.0f), 224.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.08f, .seed = 1913u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = ClWalkHeightCb,
    });

    // Natural shoreline boulders along Đầm Cả, Hoàng Giang, and moat banks.
    s_bankRocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                           "assets/textures/rock_normal.png",
                                           "assets/textures/rock_roughness.png", 180);
    for (int i = 0; i < 64; ++i) {
        const float ang = (2.0f * PI * (float)i) / 64.0f;
        const float warp = 1.0f + 0.14f * sinf(ang * 3.0f + 0.6f) + 0.08f * cosf(ang * 5.0f - 0.9f);
        const float rx = 198.0f + cosf(ang) * 32.0f * warp;
        const float rz = 8.0f + sinf(ang) * 56.0f * warp;
        if (rx < 175.5f && rz > -6.0f && rz < 16.0f) continue;
        const float r = 0.7f + 1.2f * ClHash01(9100u + (uint32_t)i * 17u);
        MapProp_AddGroundedRock(&s_bankRocks, (Vector3){rx, 0.0f, rz}, r, r * 0.52f,
                                360.0f * ClHash01(9200u + (uint32_t)i), MAP_ROCK_RIVER_STONE,
                                ClTerrainBedCb, NULL);
    }
    for (int i = 0; i < 56; ++i) {
        const float x = Lerp(-240.0f, 240.0f, (float)i / 55.0f);
        if (fabsf(x - 2.0f) < 9.0f || (x > 28.0f && x < 76.0f)) continue;
        const float side = (i & 1) ? 1.0f : -1.0f;
        const float rz = ClHoangGiangCenterZ(x) + side * (13.8f + 1.4f * ClHash01(9300u + (uint32_t)i));
        const float r = 0.6f + 0.95f * ClHash01(9400u + (uint32_t)i * 13u);
        MapProp_AddGroundedRock(&s_bankRocks, (Vector3){x, 0.0f, rz}, r, r * 0.48f,
                                360.0f * ClHash01(9500u + (uint32_t)i), MAP_ROCK_RIVER_STONE,
                                ClTerrainBedCb, NULL);
    }

    // Restrained flora: clear monumental earthen sightlines inside Thành Nội/Trung;
    // preserve authentic bamboo/broadleaf groves around outer Mạch Tràng & riverbanks.
    enum { TREE_CAP = 520 };
    MapTreePlacement *trees = MemAlloc(TREE_CAP * sizeof(*trees));
    int count = 0;
    if (trees) {
        const Vector2 groves[] = {
            {132, 114}, {138, 112}, {158, 110}, {178, 126}, {178, 150},
            {-116, 66}, {-92, 75}, {-120, -30},
            {-42, 58}, {-13, 60}, {-51, 74}, {-40, 12}, {-22, -12},
            {-24, 211}, {-7, 208}, {14, 207}, {35, 158}, {-24, 154},
            {84, 216}, {-44, 218},
            {214, -52}, {232, -16}, {234, 34}, {202, 76},
        };
        for (size_t g = 0; g < sizeof(groves) / sizeof(groves[0]) && count + 3 < TREE_CAP; ++g) {
            count += MapFlora_AppendBambooGrove(trees + count, TREE_CAP - count,
                                                groves[g], 6000u + (unsigned int)g * 31u,
                                                ClSampleGroundPoint);
        }
        for (int i = 0; i < 2400 && count < TREE_CAP; ++i) {
            const uint32_t s = 8100u + (uint32_t)i * 67u;
            const float x = Lerp(-295.0f, 295.0f, ClHash01(s));
            const float z = Lerp(-250.0f, 295.0f, ClHash01(s + 13u));
            if (ClIsFoliageExcluded(x, z, NULL)) continue;
            if (ClRoadClearance(x, z) < 5.5f) continue;
            // Keep inner & middle rampart silhouettes stark and readable (no trees blocking gates/bridges).
            if (hypotf(x, z) < 138.0f) continue;
            if (x > 10.0f && x < 48.0f && z > 120.0f && z < 166.0f) continue;
            const float y = ClWalkHeight(x, z);
            if (y < CL_WATER_Y + 0.5f) continue;
            const float sc = 0.85f + 0.72f * ClHash01(s + 29u);
            const unsigned int kindRoll = s % 7u;
            trees[count++] = (MapTreePlacement){
                .position = {x, y - 0.12f, z},
                .scaleXZ = sc,
                .scaleY = sc * (0.90f + 0.24f * ClHash01(s + 37u)),
                .rotationDeg = 360.0f * ClHash01(s + 41u),
                .phase = ClHash01(s + 47u),
                .canopyTint = ColorLerp((Color){168, 168, 122, 255}, (Color){206, 186, 134, 255}, ClHash01(s + 53u)),
                .archetype = (kindRoll < 2u) ? MAP_TREE_BAMBOO
                           : (kindRoll < 5u) ? MAP_TREE_VALLEY_BROADLEAF
                                             : MAP_TREE_GUAVA,
            };
        }
        s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 320.0f);
        MemFree(trees);
    }

    // Harvested golden-autumn rice shoots on the SW alluvial flats.
    enum { RICE_CAP = 6500 };
    MapMeadowPlacement *ricePts = MemAlloc(RICE_CAP * sizeof(*ricePts));
    if (ricePts) {
        const int riceCount = MapPaddyLayout_GenerateRice(
            &kWestPaddy, ricePts, RICE_CAP, ClTerrainBedCb, NULL, ClRoadClearanceCb, NULL);
        if (riceCount > 0) {
            const MapMeadowStyle riceStyle = {
                .rootColor = {68, 62, 36, 255}, .tipColor = {168, 146, 82, 255},
                .bladesPerClump = 5, .bladeSegments = 3, .bladeWidthScale = 0.22f,
                .chunkSize = 14.0f, .lodDistance = 42.0f, .midLodDistance = 28.0f,
                .drawDistance = 120.0f, .packedAtlas = true, .noFocalLod = true,
                .growthForm = MAP_MEADOW_GROWTH_GRASS,
                .minBladeHeight = 0.28f, .maxBladeHeight = 0.48f,
                .minBladeWidth = 0.014f, .maxBladeWidth = 0.022f,
            };
            s_rice = MapProp_CreateMeadow(ricePts, riceCount, riceStyle);
        }
        MemFree(ricePts);
    }

    MapFoliageGrid_Init(&s_foliageGrid, &(MapFoliageGridConfig){
        .cellSize = 20.0f,
        .halfExtentCells = 4,
        .spacing = 0.50f,
        .maxTuftsPerCell = 1500,
        .buildBudgetMs = 1.5f,
        .minSlopeY = 0.70f,
        .minHeight = 0.22f,
        .maxHeight = 0.52f,
        .minRadius = 0.20f,
        .maxRadius = 0.36f,
        .worldSeed = 6121u,
        .style = {
            .rootColor = {62, 58, 38, 255},
            .tipColor = {142, 132, 86, 255},
            .bladesPerClump = 7,
            .bladeSegments = 4,
            .bladeWidthScale = 0.15f,
            .chunkSize = 10.0f,
            .lodDistance = 42.0f,
            .midLodDistance = 28.0f,
            .drawDistance = 110.0f,
            .shadowDistance = 24.0f,
            .packedAtlas = true,
            .noFocalLod = true,
            .growthForm = MAP_MEADOW_GROWTH_GRASS,
            .botanicalVariation = 0.48f,
            .minBladeHeight = 0.22f,
            .maxBladeHeight = 0.58f,
            .minBladeWidth = 0.0125f,
            .maxBladeWidth = 0.0195f,
            .clumpHeightVariation = 1.00f,
        },
        .sampleSurface = ClSampleGrassSurface,
        .isExcluded = ClIsFoliageExcluded,
        .sampleDensity = ClGrassDensity,
        .ctx = NULL,
    });
}

// ============================================================================
// Shadow Caster Callback & PrepareFrame
// ============================================================================

static void ClDrawCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    ClSyncKitContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    VillageScene_DrawShadowCasters(&s_scene, depth, staticPass, lightVP, s_staticShader.shader.id != 0);
    for (int i = 0; i < 3; ++i) {
        if (MapProp_IsBoxInLight(s_landmarks[i].bounds, lightVP))
            MapProp_DrawLandmarkTree(&s_landmarks[i], WHITE, (Shader){0}, depth, staticPass);
    }
    if (s_forest.ready)
        MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.74f, 0.42f}, 0.22f);
}

static void ClShadowCasterCb(Shader depth, void *user)
{
    (void)user;
    ClDrawCasters(depth, false);
}

void CoLoa_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    for (int i = 0; i < 3; ++i) MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    EnvShadow_SetFocus(camera.target, 42.0f);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, ClBeforeBakeCb, NULL);
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture(camera.target, 160.0f);
        if (EnvShadow_IsCapturing()) {
            ClDrawCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    if (s_rice.ready) MapProp_PrepareMeadow(&s_rice, (Vector3){0});
    MapFoliageGrid_Update(&s_foliageGrid, camera.target, 6);
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

// ============================================================================
// Lifecycle (Init / Update / Draw / DrawTransparent / Unload)
// ============================================================================

static bool ClRoadDebrisSurface(float x, float z, Vector3 *point, Vector3 *normal)
{
    if (!SampleGroundSurfaceCoLoaMap(x, z, point, normal) || point->y <= CL_WATER_Y + 0.05f)
        return false;
    // Match s_roadsModel ribbon liftY (0.06m) so pebbles sit atop the road instead of under it.
    if (ClRoadClearance(x, z) < 0.05f) point->y += 0.058f;
    return true;
}

static void ClLoadZoneData(void)
{
    s_zoneLoadedCount = 0;
    MapPatchVFS_Init(&s_vfs, "assets/worlds/co_loa", "patches/co_loa", "WUXING_CO_LOA_PATCH_DIR");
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

void InitCoLoaMap(void)
{
    UnloadCoLoaMap();
    VillageKit_Init();
    VillageKit_SetStoneProfile(VK_STONE_SLATE);
    ImperialKit_SetStyle(IMP_STYLE_BRONZE_AGE);
    ClLoadZoneData();

    s_terrainShader = MapSurface_LoadShader("#define MAP_SURFACE_TERRAIN 1\n", false);
    s_staticShader  = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
    s_batchShader   = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
    s_treeShader    = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);
    s_roadShader    = MapSurface_LoadShader("#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n", false);

    ClBuildTerrain();
    s_ready = s_tileCount > 0;
    s_time = 0.0f;
    s_cameraValid = false;

    // Spawn at Bến Hàng Cổ Loa looking North across Cầu Vực & all three earthen rings!
    s_focus = (Vector3){32.0f, ClWalkHeight(32.0f, 215.5f), 215.5f};

    if (s_ready) {
        s_terrainGrain = MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
            .width = 1024, .height = 1024,
            .minX = CL_CORE_MIN_X, .maxX = CL_CORE_MAX_X,
            .minZ = CL_CORE_MIN_Z, .maxZ = CL_CORE_MAX_Z,
            .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        });
        if (s_terrainGrain.id) {
            for (int i = 0; i < s_tileCount; ++i) {
                if (s_tiles[i].model.materialCount > 0)
                    SetMaterialTexture(&s_tiles[i].model.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
            }
            if (s_skirt.materialCount > 0)
                SetMaterialTexture(&s_skirt.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
        }

        // Road ribbon sitting cleanly above plain terrain with cool mineral buff-slate tone.
        s_roadsModel = MapProp_CreateRoadRibbon(kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
            ClTerrainBedCb, NULL, 2.0f, 0.06f,
            (Color){196, 194, 184, 255}, (Color){176, 174, 166, 255}, 0.90f,
            VillageKit_GetTexture(VK_TEX_RAMMED_EARTH));

        // Flooded paddy earthen dikes (SW outer alluvial flats).
        float ewRidges[16], nsRidges[16];
        const int ewCount = MapPaddyLayout_FillEwRidges(&kWestPaddy, ewRidges, 16);
        const int nsCount = MapPaddyLayout_FillNsRidges(&kWestPaddy, nsRidges, 16);
        (void)ewCount; (void)nsCount;
        MapPaddyDikeConfig dikeCfg = {0};
        MapPaddyLayout_DikeConfig(&kWestPaddy, ewRidges, nsRidges,
            ClTerrainBedCb, ClRoadClearanceCb, NULL, 2.2f,
            VillageKit_GetTexture(VK_TEX_RAMMED_EARTH), &dikeCfg);
        s_paddyDikes = MapProp_CreatePaddyDikes(&dikeCfg);

        enum { ROAD_DEBRIS_CAP = 4200 };
        MapDebrisPlacement *roadItems = (MapDebrisPlacement *)MemAlloc(ROAD_DEBRIS_CAP * sizeof(*roadItems));
        if (roadItems) {
            const int n = MapProp_AppendPathDebris(roadItems, 0, ROAD_DEBRIS_CAP,
                                                   kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
                                                   7101u, 2.8f, 0.95f);
            s_roadDebris = MapProp_CreateDebrisSystemEx(roadItems, n, (MapDebrisConfig){
                .sampleSurface = ClRoadDebrisSurface, .style = MAP_DEBRIS_RIVER,
                .scatterChips = true, .drawDistance = 72.0f,
            });
            MemFree(roadItems);
        }

        // Sparse depth-encoded calm inland water (cool slate-steel/jade-grey Hệ Kim tone) via unified MapWaterSurface.
        const Color shallowCol = {46, 76, 86, 255};
        const Color deepCol = {14, 34, 48, 255};
        const Vector2 flow = {0.35f, 0.04f};
        Model waterMesh = MapProp_CreateDepthWaterGrid(
            CL_CORE_MIN_X, CL_CORE_MAX_X, CL_CORE_MIN_Z, CL_CORE_MAX_Z,
            3.0f, CL_WATER_Y, 0.9f,
            shallowCol, deepCol, 2.6f, flow, ClChannelBed, NULL);
        s_waterSurf = MapProp_WrapDepthWaterModel(
            waterMesh, MapProp_DefaultRiverWaterConfig(shallowCol, deepCol, 2.6f, flow, 7711u));

        // Calm non-ocean paddy water surface (radiusX = 44 << 80).
        MapWaterConfig paddyCfg = MapProp_DefaultPaddyWaterConfig(7719u);
        paddyCfg.center = (Vector3){0.5f * (kWestPaddy.minX + kWestPaddy.maxX), kWestPaddy.waterY,
                                    0.5f * (kWestPaddy.minZ + kWestPaddy.maxZ)};
        paddyCfg.maxDepth = kWestPaddy.waterY - kWestPaddy.floorY;
        s_paddyWater = MapProp_CreateWaterPatch(
            paddyCfg.center,
            kWestPaddy.maxX - kWestPaddy.minX,
            kWestPaddy.maxZ - kWestPaddy.minZ,
            paddyCfg);
        if (s_paddyWater.ready) {
            MapProp_UpdateWaterSurface(&s_paddyWater, 0.016f);
            MapProp_PrepareWaterSurface(&s_paddyWater);
        }

        s_sky = MapProp_CreateSkyDome();
        MapMist_Init(&s_mist);
        MapMist_AddVolume(&s_mist, (MapMistVolumeDesc){
            .position = {196.0f, 2.8f, 6.0f}, .extents = {48.0f, 2.6f, 64.0f},
            .color = {224, 232, 236, 255}, .density = 0.011f, .edgeSoftness = 0.78f,
            .advectSpeed = 0.10f, .advectNoiseScale = 0.18f, .advectStrength = 0.36f,
        });

        ClCreateFlora();
    }

    s_solids.count = 0;
    for (int i = 0; i < s_zoneLoadedCount; ++i) MapZoneData_AddColliders(&s_zones[i], &s_solids);
    // Đền Thượng shrine solid block
    MapProp_AddSolidCollider(&s_solids, 0.0f, -25.0f, 9.6f, 5.2f, 11.2f, false);

    VillageScene_Init(&s_scene, kSceneGroups, 5);
    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = s_focus,
        .arenaCenter = {0.0f, CL_PLAIN_Y, 0.0f},
        .arenaRadius = 260.0f,
        .hasPlayableRect = true,
        .minX = -270.0f, .maxX = 280.0f,
        .minZ = -230.0f, .maxZ = 278.0f,
    });
    MapManager_RegisterCollisionHooks("CO_LOA", CoLoa_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kCoLoaLighting, 3);
    MapLighting_SetPhase(&s_lighting, 0, false, &s_sky);
    static const float devClockTimes[] = {0.375f, 0.75f, 0.0f};
    MapLighting_UseDevTime(&s_lighting, &s_sky, devClockTimes);
    MapManager_SetGrassEditSource(NULL, &s_foliageGrid);
    MapLighting_Apply(&s_lighting, &s_sky);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, ClBeforeBakeCb, NULL);
    EnvShadow_SetFocus(s_focus, 42.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(ClShadowCasterCb, NULL);
}

void UpdateCoLoaMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
    if (s_paddyWater.ready) {
        MapProp_UpdateWaterSurface(&s_paddyWater, dt);
        MapProp_PrepareWaterSurface(&s_paddyWater);
    }
}

void DrawCoLoaMap(void)
{
    if (!s_ready) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const Color tint = s_lighting.current.propTint;
    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    const bool useBaked = (s_staticShader.shader.id != 0);

    // 1. Baked earthen ramparts, gates, shrines, foundry, Mạch Tràng & wharf architecture.
    VillageScene_DrawOpaque(&s_scene, eye, s_staticShader, &surfaceState, 0, useBaked);

    // 2. Landmark banyans & shoreline bank boulders.
    MapSurface_Begin(s_treeShader, &surfaceState, 0, false);
    for (int i = 0; i < 3; ++i) {
        if (MapProp_IsBoxVisible(s_landmarks[i].bounds))
            MapProp_DrawLandmarkTree(&s_landmarks[i], tint, s_treeShader.shader, (Shader){0}, false);
    }
    if (s_treeShader.shader.id) EndShaderMode();
    MapProp_DrawRockSystem(&s_bankRocks, false);

    // 3. Tiled terrain & delta horizon skirt.
    MapSurface_Begin(s_terrainShader, &surfaceState, 0, false);
    MapSurfaceTerrainParams tp = {
        .minX = CL_CORE_MIN_X, .maxX = CL_CORE_MAX_X,
        .minZ = CL_CORE_MIN_Z, .maxZ = CL_CORE_MAX_Z,
        .clayGradient = {140.0f, 240.0f, 0.0f, 0.0f},
        .clayColorA = {0.58f, 0.56f, 0.50f},
        .clayColorB = {0.50f, 0.49f, 0.45f},
    };
    MapPaddyLayout_TerrainParams(&kWestPaddy, &tp.paddyRect, &tp.paddyGrid, &tp.paddyGridNS);
    MapSurface_SetTerrainParams(s_terrainShader, &tp);
    for (int i = 0; i < s_tileCount; ++i) {
        if (MapProp_IsBoxVisible(s_tiles[i].bounds)) {
            if (s_tiles[i].model.materialCount > 0)
                s_tiles[i].model.materials[0].shader = s_terrainShader.shader;
            DrawModel(s_tiles[i].model, (Vector3){0}, 1.0f, tint);
        }
    }
    if (s_skirt.meshCount > 0) {
        if (s_skirt.materialCount > 0) s_skirt.materials[0].shader = s_terrainShader.shader;
        DrawModel(s_skirt, (Vector3){0.0f, -0.08f, 0.0f}, 1.0f, tint);
    }
    if (s_terrainShader.shader.id) EndShaderMode();

    // 3b. Unified gravel/damp/rut corridor shader for roads and paddy dikes.
    if (s_roadsModel.meshCount > 0 || s_paddyDikes.meshCount > 0) {
        MapSurface_Begin(s_roadShader, &surfaceState, 0, false);
        if (s_roadsModel.meshCount > 0) {
            const MapSurfaceRoadParams roadParams = MapProp_DefaultRammedEarthRoadParams();
            MapSurface_SetRoadParams(s_roadShader, &roadParams);
            MapSurface_DrawModel(s_roadsModel, tint, s_roadShader.shader, (Texture2D){0});
        }
        if (s_paddyDikes.meshCount > 0) {
            const MapSurfaceRoadParams dikeParams = MapProp_DefaultDikeRoadParams();
            MapSurface_SetRoadParams(s_roadShader, &dikeParams);
            MapSurface_DrawModel(s_paddyDikes, tint, s_roadShader.shader, (Texture2D){0});
        }
        if (s_roadShader.shader.id) EndShaderMode();
    }

    if (s_paddyWater.ready) MapProp_DrawWaterBed(&s_paddyWater, s_time);

    // 4. Dynamic bronze mechanism wheel & alpha overlays.
    ClSyncKitContext(false);
    VillageScene_DrawOverlayAndDynamic(&s_scene, s_staticShader, s_batchShader, &surfaceState, 0, useBaked);
    if (s_roadDebris.ready) MapProp_DrawDebrisSystem(&s_roadDebris, eye);

    // 5. Flooded paddy rice + sliding meadow grass grid + forest trees.
    if (s_rice.ready) MapProp_DrawMeadow(&s_rice, (Vector3){0}, s_time, (Vector2){0.74f, 0.42f}, 0.14f);
    MapFoliageGrid_Draw(&s_foliageGrid, eye, s_time, (Vector2){0.74f, 0.42f}, 0.22f);
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.74f, 0.42f}, 0.22f);

    // 6. Sky dome last for Early-Z rejection.
    MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentCoLoaMap(void)
{
    if (!s_ready) return;
    if (s_waterSurf.ready) MapProp_DrawWaterOverlay(&s_waterSurf, s_time);
    if (s_paddyWater.ready) MapProp_DrawWaterOverlay(&s_paddyWater, s_time);
}

void UnloadCoLoaMap(void)
{
    if (s_ready) {
        EnvShadow_SetMapCasterCallback(NULL, NULL);
        MapLighting_RestoreDefaults();
        MapMist_Unload(&s_mist);
        ImperialKit_SetStyle(IMP_STYLE_HAU_LE);
        VillageKit_SetStoneProfile(VK_STONE_LIMESTONE);
    }
    VillageScene_Unload(&s_scene);
    for (int i = 0; i < s_tileCount; ++i) {
        if (s_tiles[i].model.meshCount > 0) UnloadModel(s_tiles[i].model);
        s_tiles[i] = (ClTerrainTile){0};
    }
    s_tileCount = 0;
    if (s_skirt.meshCount > 0) UnloadModel(s_skirt);
    s_skirt = (Model){0};
    if (s_roadsModel.meshCount > 0) UnloadModel(s_roadsModel);
    s_roadsModel = (Model){0};
    if (s_paddyDikes.meshCount > 0) UnloadModel(s_paddyDikes);
    s_paddyDikes = (Model){0};
    MapProp_UnloadDebrisSystem(&s_roadDebris);
    MapProp_UnloadWaterSurface(&s_waterSurf);
    MapProp_UnloadMeadow(&s_rice);
    MapProp_UnloadRockSystem(&s_bankRocks);
    MapProp_UnloadSkyDome(&s_sky);
    for (int i = 0; i < 3; ++i) MapProp_UnloadLandmarkTree(&s_landmarks[i]);
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    MapProp_UnloadWaterSurface(&s_paddyWater);
    MapProp_UnloadTreeSystem(&s_forest);
    s_forest = (MapTreeSystem){0};
    MapFoliageGrid_Unload(&s_foliageGrid);
    for (int i = 0; i < s_zoneLoadedCount; ++i) MapZoneData_Free(&s_zones[i]);
    s_zoneLoadedCount = 0;
    s_solids.count = 0;
    s_ready = false;
    s_cameraValid = false;
}
