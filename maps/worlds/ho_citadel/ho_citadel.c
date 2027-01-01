// maps/worlds/ho_citadel/ho_citadel.c
// Thành nhà Hồ (Tây Đô / Thành An Tôn, Vĩnh Lộc, Thanh Hóa) — Earth-element (Hệ Thổ)
// map built on real Copernicus GLO-30 DEM (tile N20 E105, UTM Zone 48N, ±7.5 km,
// karst hills up to +221 m) and reusable maps/toolkit/ primitives (map_megalith_kit,
// map_village_kit, map_zone_data, map_foliage_grid, map_props_region).
// Real heritage monuments (Cửa Nam triple arch, Đôi rồng đá mất đầu, Đền nàng Bình
// Khương, Đàn tế Nam Giao, Giếng Vua) remain respectful and clearly separated from
// the story's fictional limestone vault (Ch. V §2.4 Sơn Hà Vô Danh).

#include "maps/worlds/ho_citadel/ho_citadel.h"

#include "environment/env_shadow.h"
#include "environment/environment_system.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_champa_kit.h"
#include "maps/toolkit/map_foliage_grid.h"
#include "maps/toolkit/map_imperial_kit.h"
#include "maps/toolkit/map_megalith_kit.h"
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

#define HC_PLAIN_Y       3.00f
#define HC_WATER_Y       1.25f
#define HC_WALL_HALF     110.0f
#define HC_MOAT_IN       114.5f
#define HC_MOAT_OUT      132.5f
#define HC_CORE_MIN_X  (-300.0f)
#define HC_CORE_MAX_X   (300.0f)
#define HC_CORE_MIN_Z  (-300.0f)
#define HC_CORE_MAX_Z   (300.0f)
#define HC_CORE_STEP     2.5f
#define HC_CORE_COLS     241
#define HC_CORE_ROWS     241
#define HC_TILE_CELLS    40
#define HC_REGION_CELLS  100
#define HC_MAX_TILES     96
#define HC_MAX_SOLIDS    192

// ============================================================================
// Roads & Four Cardinal Moat Causeway Bridges
// ============================================================================
static const MapSurfacePathSegment kRoads[] = {
    // Inner axial Hoàng Đạo & E-W cross
    {{0.0f,  24.0f}, {0.0f,  104.0f}, 3.6f},
    {{0.0f, -26.0f}, {0.0f, -104.0f}, 3.0f},
    {{24.0f,  0.0f}, {104.0f,  0.0f}, 2.8f},
    {{-24.0f, 0.0f}, {-104.0f, 0.0f}, 2.8f},
    // Outer South axial avenue -> Đàn tế Nam Giao -> Sông Bưởi bridge
    {{0.0f, 134.0f}, {0.0f, 168.0f}, 3.6f},
    {{0.0f, 196.0f}, {0.0f, 224.0f}, 3.2f},
    // Outer East road -> Đền nàng Bình Khương
    {{134.0f, 0.0f}, {154.0f, 0.0f}, 2.6f},
    {{154.0f, 0.0f}, {154.0f, 12.0f}, 2.5f},
    // Outer West road -> Công trường An Tôn -> Fictional limestone vault cleft
    {{-134.0f, 0.0f}, {-150.0f, 0.0f}, 3.0f},
    {{-162.0f, -18.0f}, {-172.0f, -110.0f}, 2.6f},
    // Outer North road
    {{0.0f, -134.0f}, {0.0f, -220.0f}, 2.8f},
};

static const Vector3 kBridgeStarts[4] = {
    {  0.0f, HC_PLAIN_Y,  112.0f}, // South (embedded inside gate threshold)
    {  0.0f, HC_PLAIN_Y, -112.0f}, // North
    {112.0f, HC_PLAIN_Y,    0.0f}, // East
    {-112.0f, HC_PLAIN_Y,   0.0f}, // West
};
static const Vector3 kBridgeEnds[4] = {
    {  0.0f, HC_PLAIN_Y,  136.5f}, // embedded solidly past moat outer bank (135.0)
    {  0.0f, HC_PLAIN_Y, -136.5f},
    {136.5f, HC_PLAIN_Y,    0.0f},
    {-136.5f, HC_PLAIN_Y,   0.0f},
};
static const float kBridgeWidths[4] = {8.4f, 6.0f, 6.0f, 6.2f};

// ============================================================================
// Lighting Phases (default: crisp mineral highland basin daylight — Hệ Thổ)
// ============================================================================
static const MapLightingPhase kHoCitadelLighting[3] = {
    // 0: Clear highland autumn-ochre & limestone slate daylight (Hệ Thổ signature)
    {
        .sky = {168, 198, 214, 255}, .propTint = {252, 246, 234, 255},
        .ambient = {158, 162, 158, 255}, .sun = {255, 240, 210, 255},
        .sunDirection = {-0.56f, -0.58f, -0.58f}, .direct = 1.22f,
        .fogNear = 220.0f, .fogFar = 3400.0f, .fogDensity = 0.0009f, .fogCoverage = 0.24f,
        .post = {.enabled = true, .exposure = 1.00f, .contrast = 1.10f, .saturation = 1.00f,
                 .bloomIntensity = 0.14f, .bloomThreshold = 1.28f, .bloomKnee = 0.36f, .bloomScatter = 0.48f,
                 .hueRestore = 0.18f, .highlightProtection = 0.56f, .gtaoStrength = 0.54f,
                 .shadowTint = {0.88f, 0.92f, 1.00f}, .highlightTint = {1.06f, 1.02f, 0.92f}, .gtaoTint = {0.64f, 0.62f, 0.56f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.60f, .cloud = 0.34f, .mist = 0.38f,
    },
    // 1: Golden mountain dusk
    {
        .sky = {196, 156, 128, 255}, .propTint = {244, 216, 186, 255},
        .ambient = {128, 122, 124, 255}, .sun = {252, 194, 134, 255},
        .sunDirection = {-0.76f, -0.30f, -0.58f}, .direct = 1.04f,
        .fogNear = 160.0f, .fogFar = 2600.0f, .fogDensity = 0.0014f, .fogCoverage = 0.38f,
        .post = {.enabled = true, .exposure = 1.02f, .contrast = 1.10f, .saturation = 1.04f,
                 .bloomIntensity = 0.18f, .bloomThreshold = 1.18f, .bloomKnee = 0.38f, .bloomScatter = 0.52f,
                 .hueRestore = 0.18f, .highlightProtection = 0.52f, .gtaoStrength = 0.56f,
                 .shadowTint = {0.88f, 0.88f, 1.04f}, .highlightTint = {1.08f, 0.98f, 0.84f}, .gtaoTint = {0.62f, 0.56f, 0.50f}},
        .night = 0.30f, .moonOcclusion = 0.2f, .godRay = 0.72f, .cloud = 0.42f, .mist = 0.58f,
    },
    // 2: Moonlit stone fortress night
    {
        .sky = {34, 46, 66, 255}, .propTint = {146, 158, 174, 255},
        .ambient = {64, 74, 92, 255}, .sun = {198, 210, 228, 255},
        .sunDirection = {-0.46f, -0.68f, -0.56f}, .direct = 0.58f,
        .fogNear = 130.0f, .fogFar = 2200.0f, .fogDensity = 0.0017f, .fogCoverage = 0.42f,
        .post = {.enabled = true, .exposure = 1.08f, .contrast = 1.08f, .saturation = 0.96f,
                 .bloomIntensity = 0.24f, .bloomThreshold = 1.08f, .bloomKnee = 0.40f, .bloomScatter = 0.58f,
                 .hueRestore = 0.18f, .highlightProtection = 0.52f, .gtaoStrength = 0.48f,
                 .shadowTint = {0.86f, 0.90f, 1.06f}, .highlightTint = {1.04f, 0.98f, 0.90f}, .gtaoTint = {0.58f, 0.60f, 0.66f}},
        .night = 1.0f, .moonOcclusion = 0.0f, .godRay = 0.22f, .cloud = 0.26f, .mist = 0.72f,
    },
};

// ============================================================================
// Runtime State
// ============================================================================
typedef struct {
    Model       model;
    BoundingBox bounds;
} HcTerrainTile;

static MapRegionTerrain      s_region;
static bool                  s_hasDem;
static MapPatchVFS           s_vfs;
static MapWorldManifest      s_manifest;
static MapZoneData           s_zones[4]; // 0:tay_do, 1:an_ton, 2:binh_khuong, 3:nam_giao
static int                   s_zoneLoadedCount;

static HcTerrainTile         s_tiles[HC_MAX_TILES];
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
static MapRockSystem         s_rocks;
static MapSkyDome            s_sky;
static MapMistSystem         s_mist;
static MapLightingController s_lighting;
static VillageScene          s_scene;
static MapTreeSystem         s_forest;
static MapLandmarkTree       s_landmarks[2];
static MapFoliageGrid        s_foliageGrid;
static MapSolidCollider      s_solidItems[HC_MAX_SOLIDS];
static MapSolidColliderSet   s_solids = {s_solidItems, 0, HC_MAX_SOLIDS};
static Vector3               s_focus;
static Camera3D              s_camera;
static bool                  s_cameraValid;
static bool                  s_ready;
static float                 s_time;

// ============================================================================
// Spatial Math, Moat, River & Real-DEM Blending
// ============================================================================
static float HcSmooth(float e0, float e1, float v)
{
    const float span = e1 - e0;
    if (fabsf(span) < 1e-6f) return (v >= e1) ? 1.0f : 0.0f;
    const float t = Clamp((v - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float HcHash01(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static float HcPointSegDist(Vector2 p, Vector2 a, Vector2 b)
{
    const float dx = b.x - a.x, dz = b.y - a.y;
    const float l2 = dx * dx + dz * dz;
    const float t = (l2 > 1e-6f) ? Clamp(((p.x - a.x) * dx + (p.y - a.y) * dz) / l2, 0.0f, 1.0f) : 0.0f;
    return hypotf(p.x - (a.x + dx * t), p.y - (a.y + dz * t));
}

// Square ring moat just outside the limestone citadel walls (114.5 .. 132.5 m)
static float HcMoatMask(float x, float z)
{
    const float d = fmaxf(fabsf(x), fabsf(z));
    if (d <= HC_MOAT_IN - 2.0f || d >= HC_MOAT_OUT + 2.5f) return 0.0f;
    return HcSmooth(HC_MOAT_IN - 2.0f, HC_MOAT_IN + 1.5f, d) *
           (1.0f - HcSmooth(HC_MOAT_OUT - 1.5f, HC_MOAT_OUT + 2.5f, d));
}

// Southern valley river hint (Sông Bưởi flanking Đàn tế Nam Giao to the south)
static float HcRiverCenterZ(float x)
{
    return 246.0f + 10.0f * sinf(x * 0.008f + 0.5f);
}

static float HcRiverMask(float x, float z)
{
    const float d = fabsf(z - HcRiverCenterZ(x));
    return 1.0f - HcSmooth(19.0f, 26.5f, d);
}

static float HcDemHeight(float x, float z)
{
    return s_hasDem ? MapProp_SampleRegionHeight(&s_region, x, z) : 0.0f;
}

static float HcTerrainBedY(float x, float z)
{
    const float demY = HcDemHeight(x, z);
    const float boxDist = fmaxf(fabsf(x), fabsf(z));
    if (boxDist >= 560.0f) return demY;

    const float blendToDem = HcSmooth(240.0f, 300.0f, boxDist);
    float coreY = HC_PLAIN_Y;

    if (boxDist < 300.0f) {
        for (int i = 0; i < s_zoneLoadedCount; ++i)
            coreY = MapZoneData_ApplyHeightStamps(&s_zones[i], x, z, coreY);
    }

    float yBase = Lerp(coreY, demY, blendToDem);

    if (boxDist < 300.0f) {
        const float mm = HcMoatMask(x, z);
        if (mm > 0.0f) yBase = Lerp(yBase, -0.55f, mm);
        // Carve pit inside Giếng Vua stepped well (38, 182) so step rings stay visible
        if (fabsf(x - 38.0f) < 3.9f && fabsf(z - 182.0f) < 3.9f) {
            yBase = fminf(yBase, 0.70f);
        }
    }
    const float riverFade = 1.0f - HcSmooth(460.0f, 560.0f, boxDist);
    if (riverFade > 0.0f) {
        const float rv = HcRiverMask(x, z) * riverFade;
        if (rv > 0.0f) yBase = Lerp(yBase, -1.8f, rv);
    }
    return yBase;
}

static float HcTerrainBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    return HcTerrainBedY(x, z);
}

// Strict engineered-water mask so low outer DEM pockets never flood accidentally.
static float HcWaterBedCb(float x, float z, void *ctx)
{
    (void)ctx;
    if (HcMoatMask(x, z) > 0.05f || HcRiverMask(x, z) > 0.05f) {
        const float y = HcTerrainBedY(x, z);
        if (y < HC_WATER_Y) return y;
    }
    return HC_WATER_Y + 5.0f;
}

static float HcRoadClearance(float x, float z)
{
    const Vector2 p = {x, z};
    float best = 1.0e9f;
    for (size_t i = 0; i < sizeof(kRoads) / sizeof(kRoads[0]); ++i)
        best = fminf(best, HcPointSegDist(p, kRoads[i].a, kRoads[i].b) - kRoads[i].halfWidth);
    return best;
}

static float HcWalkHeight(float x, float z)
{
    Vector3 bp;
    for (int i = 0; i < 4; ++i) {
        const MapBridge br = MapBridge_Foot(kBridgeStarts[i], kBridgeEnds[i], kBridgeWidths[i], 0.42f);
        if (MapBridge_Sample(&br, x, z, &bp, NULL)) return bp.y;
    }
    return HcTerrainBedY(x, z);
}

static float HcWalkHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return HcWalkHeight(x, z);
}

static bool HcIsFoliageExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    if (HcTerrainBedY(x, z) < HC_WATER_Y + 0.35f) return true;
    if (HcRoadClearance(x, z) < 1.2f) return true;
    const float d = fmaxf(fabsf(x), fabsf(z));
    if (d > HC_WALL_HALF - 7.5f && d < HC_MOAT_OUT + 2.5f) return true;
    // Keep inner royal palace avenue, An Tôn quarry, Bình Khương shrine, and Nam Giao clear
    if (fabsf(x) < 34.0f && z > -38.0f && z < 104.0f) return true;
    if (x > -186.0f && x < -138.0f && z > -30.0f && z < 42.0f) return true;
    if (x > 140.0f && x < 178.0f && z > -8.0f && z < 42.0f) return true;
    if (x > -34.0f && x < 50.0f && z > 152.0f && z < 214.0f) return true;
    if (fabsf(x) > 130.0f && fabsf(x) < 164.0f && fabsf(z) < 14.0f) return true; // clear East/West gate approaches
    if (hypotf(x + 172.0f, z + 126.0f) < 16.0f) return true;
    for (int i = 0; i < s_zoneLoadedCount; ++i)
        if (MapZoneData_IsFoliageExcluded(&s_zones[i], x, z)) return true;
    return false;
}

static bool HcSampleGrassSurface(float x, float z, Vector3 *pos, Vector3 *normal, void *ctx)
{
    (void)ctx;
    const float y = HcTerrainBedY(x, z);
    const float dx = HcTerrainBedY(x + 0.9f, z) - HcTerrainBedY(x - 0.9f, z);
    const float dz = HcTerrainBedY(x, z + 0.9f) - HcTerrainBedY(x, z - 0.9f);
    if (pos) *pos = (Vector3){x, y, z};
    if (normal) *normal = Vector3Normalize((Vector3){-dx, 1.8f, -dz});
    return true;
}

static float HcGrassDensity(float x, float z, float y, Vector3 normal, void *ctx)
{
    (void)y; (void)ctx;
    if (normal.y < 0.72f) return 0.0f;
    if (HcIsFoliageExcluded(x, z, NULL)) return 0.0f;
    return 0.44f + 0.28f * sinf(x * 0.04f + z * 0.03f);
}

// ============================================================================
// Public Queries (matched to scripts/generate_map_registry.py)
// ============================================================================
float GetGroundHeightHoCitadelMap(float x, float z)
{
    return HcWalkHeight(x, z);
}

bool SampleGroundSurfaceHoCitadelMap(float x, float z, Vector3 *outPos, Vector3 *outNormal)
{
    const float y = HcWalkHeight(x, z);
    const float dx = HcWalkHeight(x + 0.6f, z) - HcWalkHeight(x - 0.6f, z);
    const float dz = HcWalkHeight(x, z + 0.6f) - HcWalkHeight(x, z - 0.6f);
    if (outPos) *outPos = (Vector3){x, y, z};
    if (outNormal) *outNormal = Vector3Normalize((Vector3){-dx, 1.2f, -dz});
    return true;
}

bool GetWaterInfoHoCitadelMap(float x, float z, float *outSurfaceY, float *outDepth)
{
    const float bedY = HcTerrainBedY(x, z);
    if ((HcMoatMask(x, z) > 0.05f || HcRiverMask(x, z) > 0.05f) && bedY < HC_WATER_Y - 0.05f) {
        if (outSurfaceY) *outSurfaceY = HC_WATER_Y;
        if (outDepth) *outDepth = HC_WATER_Y - bedY;
        return true;
    }
    return false;
}

void SetWaterInteractorHoCitadelMap(Vector3 pos, Vector3 vel, float radius)
{
    if (!s_waterSurf.ready) return;
    float surfY = 0.0f, depth = 0.0f;
    float sub = (GetWaterInfoHoCitadelMap(pos.x, pos.z, &surfY, &depth) && depth > 0.01f)
                    ? Clamp((surfY + 0.25f - pos.y) / 0.60f, 0.0f, 1.0f)
                    : 0.0f;
    MapProp_SetWaterInteractor(&s_waterSurf, pos, vel, radius, sub);
}

void AddWaterRippleHoCitadelMap(Vector3 pos, float radius, float strength)
{
    if (s_waterSurf.ready) MapProp_AddWaterRipple(&s_waterSurf, pos, radius, strength);
}

bool HoCitadel_FindAnchorById(const char *anchorId, Vector3 *outPos)
{
    if (!anchorId || !anchorId[0]) return false;
    for (int i = 0; i < s_zoneLoadedCount; ++i) {
        Vector2 xz;
        if (MapZoneData_FindAnchor(&s_zones[i], anchorId, &xz)) {
            if (outPos) *outPos = (Vector3){xz.x, HcWalkHeight(xz.x, xz.y), xz.y};
            return true;
        }
    }
    return false;
}

void HoCitadel_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    MapProp_ResolveSolidCollisions(&s_solids, pos, agentRadius, stepHeight, inOutGroundY,
                                   HcWalkHeightCb, NULL);
}

// ============================================================================
// Terrain Mesh Tiling & Real-DEM Surrounding Karst Hills (Hệ Thổ ochre/limestone)
// ============================================================================
static Color HcTerrainVertexColor(float x, float y, float z, Vector3 normal)
{
    const float grain = Clamp(0.5f + 0.22f * sinf(x * 0.05f + z * 0.035f) +
                              0.16f * cosf(z * 0.07f - x * 0.04f), 0.0f, 1.0f);
    // Warm ochre-olive basin grass, pale limestone karst slopes, forested slate peaks
    const Color basinGrass = ColorLerp((Color){118, 128,  82, 255}, (Color){152, 146,  92, 255}, grain);
    const Color limeSlope  = ColorLerp((Color){136, 134, 120, 255}, (Color){158, 154, 138, 255}, grain);
    const Color karstPeak  = ColorLerp((Color){ 78,  98,  82, 255}, (Color){108, 118, 102, 255}, grain);
    const float slope = 1.0f - normal.y;
    Color col = ColorLerp(basinGrass, limeSlope, HcSmooth(0.10f, 0.34f, slope) * 0.88f);
    if (y > 14.0f) col = ColorLerp(col, karstPeak, HcSmooth(14.0f, 80.0f, y) * 0.78f);
    if (y < HC_WATER_Y + 0.65f && hypotf(x, z) < 340.0f) {
        col = ColorLerp((Color){ 96,  94,  82, 255}, col, HcSmooth(HC_WATER_Y - 0.1f, HC_WATER_Y + 0.65f, y));
    }
    const float road = 1.0f - HcSmooth(-0.4f, 1.2f, HcRoadClearance(x, z));
    col = ColorLerp(col, (Color){164, 158, 142, 255}, road * 0.80f);
    return col;
}

static Model HcBuildMeshFromAxes(const float *xs, int cols, const float *zs, int rows)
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
            const float y = HcTerrainBedY(x, z);
            const float stepSample = (fabsf(x) > 300.0f || fabsf(z) > 300.0f) ? 15.0f : 0.9f;
            const float dx = HcTerrainBedY(x + stepSample, z) - HcTerrainBedY(x - stepSample, z);
            const float dz = HcTerrainBedY(x, z + stepSample) - HcTerrainBedY(x, z - stepSample);
            const Vector3 n = Vector3Normalize((Vector3){-dx, 2.0f * stepSample, -dz});
            const Color col = HcTerrainVertexColor(x, y, z, n);
            const int i = r * cols + c;
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = y;
            mesh.vertices[i * 3 + 2] = z;
            mesh.texcoords[i * 2] = 0.0f;
            mesh.texcoords[i * 2 + 1] = HcSmooth(240.0f, 300.0f, fmaxf(fabsf(x), fabsf(z)));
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

static Model HcCreateRegionMeshCb(const float *xs, int cols, const float *zs, int rows, void *ctx)
{
    (void)ctx;
    return HcBuildMeshFromAxes(xs, cols, zs, rows);
}

static void HcBuildCoreTerrain(void)
{
    s_tileCount = 0;
    float xs[HC_TILE_CELLS + 1], zs[HC_TILE_CELLS + 1];
    for (int r = 0; r < HC_CORE_ROWS - 1 && s_tileCount < HC_MAX_TILES; r += HC_TILE_CELLS) {
        const int r1 = (r + HC_TILE_CELLS < HC_CORE_ROWS - 1) ? (r + HC_TILE_CELLS) : (HC_CORE_ROWS - 1);
        const int nRows = (r1 - r) + 1;
        for (int i = 0; i < nRows; ++i) zs[i] = HC_CORE_MIN_Z + (float)(r + i) * HC_CORE_STEP;
        for (int c = 0; c < HC_CORE_COLS - 1 && s_tileCount < HC_MAX_TILES; c += HC_TILE_CELLS) {
            const int c1 = (c + HC_TILE_CELLS < HC_CORE_COLS - 1) ? (c + HC_TILE_CELLS) : (HC_CORE_COLS - 1);
            const int nCols = (c1 - c) + 1;
            for (int i = 0; i < nCols; ++i) xs[i] = HC_CORE_MIN_X + (float)(c + i) * HC_CORE_STEP;
            Model m = HcBuildMeshFromAxes(xs, nCols, zs, nRows);
            if (m.meshCount > 0) {
                s_tiles[s_tileCount++] = (HcTerrainTile){
                    .model = m,
                    .bounds = GetMeshBoundingBox(m.meshes[0]),
                };
            }
        }
    }
}

// ============================================================================
// VillageScene Architectural Builders (Megalith Toolkit)
// ============================================================================
static void HcDrawTayDoGroup(void *user)
{
    (void)user;
    const float y = HC_PLAIN_Y;
    const float h = 6.2f, th = 5.4f;
    // Four massive unbonded dry-stone curtain walls (CCW winding -> local +Z outward!)
    // South wall: triple-arch Cửa Nam opening (gapWidth=20.0 centered at 110.0)
    MegalithKit_DrawStoneWallSpan((Vector3){-HC_WALL_HALF, y,  HC_WALL_HALF},
                                  (Vector3){ HC_WALL_HALF, y,  HC_WALL_HALF},
                                  h, th, HC_WALL_HALF - 10.0f, 20.0f, 6001u);
    // East wall: single-arch Cửa Đông opening (gapWidth=11.4 centered at 110.0)
    MegalithKit_DrawStoneWallSpan((Vector3){ HC_WALL_HALF, y,  HC_WALL_HALF},
                                  (Vector3){ HC_WALL_HALF, y, -HC_WALL_HALF},
                                  h, th, HC_WALL_HALF - 5.7f, 11.4f, 6011u);
    // North wall: single-arch Cửa Bắc opening
    MegalithKit_DrawStoneWallSpan((Vector3){ HC_WALL_HALF, y, -HC_WALL_HALF},
                                  (Vector3){-HC_WALL_HALF, y, -HC_WALL_HALF},
                                  h, th, HC_WALL_HALF - 5.7f, 11.4f, 6021u);
    // West wall: single-arch Cửa Tây opening
    MegalithKit_DrawStoneWallSpan((Vector3){-HC_WALL_HALF, y, -HC_WALL_HALF},
                                  (Vector3){-HC_WALL_HALF, y,  HC_WALL_HALF},
                                  h, th, HC_WALL_HALF - 5.7f, 11.4f, 6031u);
    // Corner buttress bastion piers locking the four right angles cleanly
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            MegalithKit_DrawQuarryBlock((Vector3){(float)sx * HC_WALL_HALF, y - 0.5f, (float)sz * HC_WALL_HALF},
                                        0.0f, 7.6f, 7.6f, h + 1.1f, false, 6050u + (unsigned int)(sx * 3 + sz + 5));
        }
    }
    // Four stone-deck causeway bridges across the exterior moat
    const Color tint = s_lighting.current.propTint;
    for (int i = 0; i < 4; ++i) {
        const MapBridge br = MapBridge_Foot(kBridgeStarts[i], kBridgeEnds[i], kBridgeWidths[i], 0.42f);
        VillageKit_DrawBridgeDeck(&br, tint);
        for (int k = 1; k <= 2; ++k) {
            const float t = (float)k / 3.0f;
            const Vector3 pm = Vector3Lerp(kBridgeStarts[i], kBridgeEnds[i], t);
            const float py = MapBridge_Height(&br, k * 2 + 1);
            const bool alongZ = (i < 2);
            for (int side = -1; side <= 1; side += 2) {
        const float off = (float)side * (kBridgeWidths[i] * 0.42f);
        const Vector3 p0 = {pm.x + (alongZ ? off : 0.0f), -1.0f, pm.z + (alongZ ? 0.0f : off)};
        const Vector3 p1 = {p0.x, py, p0.z};
        VillageBake_EmitCylinderEx(p0, p1, 0.24f, 0.20f, 8, ColorTint((Color){106, 114, 110, 255}, tint));
            }
        }
    }
    // Raised excavated royal palace terrace connecting South & North headless dragon stairs!
    MegalithKit_DrawQuarryBlock((Vector3){0.0f, y - 0.10f, -7.0f}, 0.0f, 29.2f, 34.0f, 1.92f, false, 6081u);
    if (s_zoneLoadedCount > 0) MapZoneData_DrawProps(&s_zones[0], HcWalkHeightCb, NULL);
}

static void HcDrawAnTonGroup(void *user)
{
    (void)user;
    // Recessed dark limestone portal arch framing the fictional NW Story Vault cleft
    MegalithKit_DrawPomeloArchGate((Vector3){-172.0f, HcWalkHeight(-172.0f, -132.0f), -132.0f},
                                   0.0f, 1, 12.6f, 7.4f, 6199u);
    VillageBake_EmitCylinder((Vector3){-172.0f, HcWalkHeight(-172.0f, -132.0f) + 0.1f, -134.5f},
                             2.7f, 2.7f, 5.2f, 10, (Color){22, 24, 26, 255});
    if (s_zoneLoadedCount > 1) MapZoneData_DrawProps(&s_zones[1], HcWalkHeightCb, NULL);
}

static void HcDrawBinhKhuongGroup(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 2) MapZoneData_DrawProps(&s_zones[2], HcWalkHeightCb, NULL);
}

static void HcDrawNamGiaoGroup(void *user)
{
    (void)user;
    if (s_zoneLoadedCount > 3) MapZoneData_DrawProps(&s_zones[3], HcWalkHeightCb, NULL);
}

static const VillageSceneGroup kSceneGroups[4] = {
    {{{-142.0f, -2.0f, -142.0f}, {142.0f, 18.0f, 142.0f}}, HcDrawTayDoGroup, NULL, NULL, {0.0f, 5.0f, 110.0f, 0}},
    {{{-194.0f, -2.0f, -146.0f}, {-136.0f, 14.0f, 46.0f}}, HcDrawAnTonGroup, NULL, NULL, {-162.0f, 4.5f, 6.0f, 0}},
    {{{136.0f, -2.0f, -14.0f}, {184.0f, 14.0f, 48.0f}}, HcDrawBinhKhuongGroup, NULL, NULL, {158.0f, 4.5f, 16.0f, 0}},
    {{{-36.0f, -3.0f, 138.0f}, {54.0f, 16.0f, 214.0f}}, HcDrawNamGiaoGroup, NULL, NULL, {0.0f, 5.0f, 182.0f, 0}},
};

static void HcSyncKitContext(bool shadowPass)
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
    MegalithKit_SetContext(&ctx);
}

static void HcBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    HcSyncKitContext(shadowPass);
}

// ============================================================================
// Flora & Limestone Karst Rocks
// ============================================================================
static void HcCreateFlora(void)
{
    s_landmarks[0] = MapProp_BakeLandmarkTreeLods((Vector3){-48.0f, HcWalkHeight(-48.0f, 146.0f), 146.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.12f, .seed = 9501u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = HcWalkHeightCb,
    });
    s_landmarks[1] = MapProp_BakeLandmarkTreeLods((Vector3){174.0f, HcWalkHeight(174.0f, 4.0f), 4.0f}, (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.05f, .seed = 9507u,
        .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = HcWalkHeightCb,
    });

    s_rocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                       "assets/textures/rock_normal.png",
                                       "assets/textures/rock_roughness.png", 140);
    // Scattered quarry stone outcrops framing An Tôn yard & NW fictional story vault cleft
    static const Vector3 kVaultBoulders[5] = {
        {-184.0f, 0.0f, -134.0f}, {-160.0f, 0.0f, -136.0f},
        {-178.0f, 0.0f, -142.0f}, {-166.0f, 0.0f, -143.0f},
        {-172.0f, 0.0f, -145.0f},
    };
    for (int i = 0; i < 5; ++i) {
        const float r = 3.2f + 1.4f * HcHash01(9600u + (uint32_t)i * 29u);
        MapProp_AddGroundedRock(&s_rocks, kVaultBoulders[i], r, r * 1.15f,
                                360.0f * HcHash01(9650u + (uint32_t)i), MAP_ROCK_LIMESTONE,
                                HcTerrainBedCb, NULL);
    }
    for (int i = 0; i < 36; ++i) {
        const float ang = (float)i * 0.45f;
        const float x = Lerp(-220.0f, -182.0f, HcHash01(9700u + (uint32_t)i));
        const float z = Lerp(-50.0f, 60.0f, HcHash01(9750u + (uint32_t)i));
        if (HcIsFoliageExcluded(x, z, NULL)) continue;
        const float r = 0.75f + 1.1f * HcHash01(9800u + (uint32_t)i * 13u);
        MapProp_AddGroundedRock(&s_rocks, (Vector3){x, 0.0f, z}, r, r * 0.58f,
                                ang * RAD2DEG, MAP_ROCK_LIMESTONE, HcTerrainBedCb, NULL);
    }

    enum { TREE_CAP = 380 };
    MapTreePlacement *trees = MemAlloc(TREE_CAP * sizeof(*trees));
    int count = 0;
    if (trees) {
        for (int i = 0; i < 2400 && count < TREE_CAP; ++i) {
            const uint32_t s = 10100u + (uint32_t)i * 73u;
            const float x = Lerp(-290.0f, 290.0f, HcHash01(s));
            const float z = Lerp(-290.0f, 290.0f, HcHash01(s + 13u));
            if (HcIsFoliageExcluded(x, z, NULL)) continue;
            if (HcRoadClearance(x, z) < 4.5f) continue;
            if (fabsf(x) < 26.0f && z > 126.0f && z < 176.0f) continue; // keep Cửa Nam vista clear!
            const float y = HcWalkHeight(x, z);
            if (y < HC_WATER_Y + 0.55f) continue;
            const float sc = 0.85f + 0.72f * HcHash01(s + 29u);
            const unsigned int kindRoll = s % 5u;
            trees[count++] = (MapTreePlacement){
                .position = {x, y - 0.12f, z},
                .scaleXZ = sc,
                .scaleY = sc * (0.94f + 0.24f * HcHash01(s + 37u)),
                .rotationDeg = 360.0f * HcHash01(s + 41u),
                .phase = HcHash01(s + 47u),
                .canopyTint = ColorLerp((Color){ 96, 128,  78, 255}, (Color){142, 148,  86, 255}, HcHash01(s + 53u)),
                .archetype = (kindRoll < 3u) ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_GUAVA,
            };
        }
        s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 480.0f);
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
        .worldSeed = 9921u,
        .style = {
            .rootColor = { 62,  66,  42, 255},
            .tipColor = {138, 140,  82, 255},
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
        .sampleSurface = HcSampleGrassSurface,
        .isExcluded = HcIsFoliageExcluded,
        .sampleDensity = HcGrassDensity,
        .ctx = NULL,
    });
}

// ============================================================================
// Shadow Callback & PrepareFrame
// ============================================================================
static void HcDrawCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    HcSyncKitContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    VillageScene_DrawShadowCasters(&s_scene, depth, staticPass, lightVP, s_staticShader.shader.id != 0);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxInLight(s_landmarks[i].bounds, lightVP))
            MapProp_DrawLandmarkTree(&s_landmarks[i], WHITE, (Shader){0}, depth, staticPass);
    }
    if (s_forest.ready)
        MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.66f, 0.46f}, 0.20f);
}

static void HcShadowCasterCb(Shader depth, void *user)
{
    (void)user;
    HcDrawCasters(depth, false);
}

void HoCitadel_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    for (int i = 0; i < 2; ++i) MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    EnvShadow_SetFocus(camera.target, 52.0f);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, HcBeforeBakeCb, NULL);
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture(camera.target, 200.0f);
        if (EnvShadow_IsCapturing()) {
            HcDrawCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    MapFoliageGrid_Update(&s_foliageGrid, camera.target, 6);
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

// ============================================================================
// Lifecycle (Init / Update / Draw / DrawTransparent / Unload)
// ============================================================================
static bool HcRoadDebrisSurface(float x, float z, Vector3 *point, Vector3 *normal)
{
    if (!SampleGroundSurfaceHoCitadelMap(x, z, point, normal) || point->y <= HC_WATER_Y + 0.05f)
        return false;
    if (HcRoadClearance(x, z) < 0.05f) point->y += 0.058f;
    return true;
}

static void HcLoadZoneData(void)
{
    s_zoneLoadedCount = 0;
    MapPatchVFS_Init(&s_vfs, "assets/worlds/ho_citadel", "patches/ho_citadel", "WUXING_HO_CITADEL_PATCH_DIR");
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

void InitHoCitadelMap(void)
{
    UnloadHoCitadelMap();
    VillageKit_Init();
    VillageKit_SetStoneProfile(VK_STONE_LIMESTONE);
    HcLoadZoneData();

    const char *elevPath = (s_manifest.elevationAsset[0])
        ? s_manifest.elevationAsset
        : "assets/maps/ho_citadel/elevation.bin";
    s_hasDem = MapProp_LoadRegionElevation(&s_region, elevPath,
        HC_CORE_STEP, HC_CORE_MIN_X, HC_CORE_MIN_Z, HC_CORE_MAX_X, HC_CORE_MAX_Z);

    s_terrainShader = MapSurface_LoadShader("#define MAP_SURFACE_TERRAIN 1\n", false);
    s_staticShader  = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
    s_batchShader   = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
    s_treeShader    = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);
    s_roadShader    = MapSurface_LoadShader("#define MAP_SURFACE_APPROACH 1\n#define MAP_CART_ROAD 1\n", false);

    HcBuildCoreTerrain();
    if (s_hasDem) {
        MapProp_BuildRegionTiles(&s_region, HC_CORE_MIN_X, HC_CORE_MIN_Z, HC_CORE_STEP,
                                 HC_CORE_COLS, HC_CORE_ROWS, HC_REGION_CELLS,
                                 HcCreateRegionMeshCb, NULL);
    }
    s_ready = (s_tileCount > 0);
    s_time = 0.0f;
    s_cameraValid = false;

    // Spawn on South Gate ceremonial causeway facing the triple-arch Cửa Nam!
    s_focus = (Vector3){0.0f, HcWalkHeight(0.0f, 148.0f), 148.0f};

    if (s_ready) {
        s_terrainGrain = MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
            .width = 1024, .height = 1024,
            .minX = HC_CORE_MIN_X, .maxX = HC_CORE_MAX_X,
            .minZ = HC_CORE_MIN_Z, .maxZ = HC_CORE_MAX_Z,
            .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        });
        if (s_terrainGrain.id) {
            for (int i = 0; i < s_tileCount; ++i) {
                if (s_tiles[i].model.materialCount > 0)
                    SetMaterialTexture(&s_tiles[i].model.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
            }
        }

        s_roadsModel = MapProp_CreateRoadRibbon(kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
            HcTerrainBedCb, NULL, 2.0f, 0.06f,
            (Color){174, 168, 152, 255}, (Color){142, 138, 126, 255}, 0.88f,
            VillageKit_GetTexture(VK_TEX_STONE));

        enum { ROAD_DEBRIS_CAP = 4200 };
        MapDebrisPlacement *roadItems = (MapDebrisPlacement *)MemAlloc(ROAD_DEBRIS_CAP * sizeof(*roadItems));
        if (roadItems) {
            const int n = MapProp_AppendPathDebris(roadItems, 0, ROAD_DEBRIS_CAP,
                                                   kRoads, (int)(sizeof(kRoads) / sizeof(kRoads[0])),
                                                   7401u, 2.6f, 0.85f);
            s_roadDebris = MapProp_CreateDebrisSystemEx(roadItems, n, (MapDebrisConfig){
                .sampleSurface = HcRoadDebrisSurface, .style = MAP_DEBRIS_MINERAL,
                .scatterChips = true, .drawDistance = 72.0f,
            });
            MemFree(roadItems);
        }

        const Color shallowCol = {38, 82, 80, 255};
        const Color deepCol = {10, 32, 42, 255};
        const Vector2 flow = {0.36f, 0.03f};
        Model waterMesh = MapProp_CreateDepthWaterGrid(
            -560.0f, 560.0f, -560.0f, 560.0f,
            6.0f, HC_WATER_Y, 0.9f,
            shallowCol, deepCol, 2.8f, flow, HcWaterBedCb, NULL);
        s_waterSurf = MapProp_WrapDepthWaterModel(
            waterMesh, MapProp_DefaultRiverWaterConfig(shallowCol, deepCol, 2.8f, flow, 7741u));

        s_sky = MapProp_CreateSkyDome();
        MapMist_Init(&s_mist);
        HcCreateFlora();
    }

    s_solids.count = 0;
    for (int i = 0; i < s_zoneLoadedCount; ++i) MapZoneData_AddColliders(&s_zones[i], &s_solids);

    VillageScene_Init(&s_scene, kSceneGroups, 4);
    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = s_focus,
        .arenaCenter = {0.0f, HC_PLAIN_Y, 0.0f},
        .arenaRadius = 260.0f,
        .hasPlayableRect = true,
        .minX = -270.0f, .maxX = 270.0f,
        .minZ = -260.0f, .maxZ = 270.0f,
    });
    MapManager_RegisterCollisionHooks("HO_CITADEL", HoCitadel_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kHoCitadelLighting, 3);
    MapLighting_SetPhase(&s_lighting, 0, false, &s_sky);
    static const float devClockTimes[] = {0.583333f, 0.75f, 0.0f};
    MapLighting_UseDevTime(&s_lighting, &s_sky, devClockTimes);
    MapManager_SetGrassEditSource(NULL, &s_foliageGrid);
    MapLighting_Apply(&s_lighting, &s_sky);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, HcBeforeBakeCb, NULL);
    EnvShadow_SetFocus(s_focus, 52.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(HcShadowCasterCb, NULL);
}

void UpdateHoCitadelMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
}

void DrawHoCitadelMap(void)
{
    if (!s_ready) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const Color tint = s_lighting.current.propTint;
    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    const bool useBaked = (s_staticShader.shader.id != 0);

    // 1. Baked limestone ashlar citadel, triple-arch gates, dragon stairs, quarry, shrine & Nam Giao
    VillageScene_DrawOpaque(&s_scene, eye, s_staticShader, &surfaceState, 0, useBaked);

    // 2. Landmark banyans & limestone karst outcrops
    MapSurface_Begin(s_treeShader, &surfaceState, 0, false);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxVisible(s_landmarks[i].bounds))
            MapProp_DrawLandmarkTree(&s_landmarks[i], tint, s_treeShader.shader, (Shader){0}, false);
    }
    if (s_treeShader.shader.id) EndShaderMode();
    MapProp_DrawRockSystem(&s_rocks, false);

    // 3. Core terrain + real Copernicus GLO-30 karst DEM tiles out to ±7.5 km
    MapSurface_Begin(s_terrainShader, &surfaceState, 0, false);
    const MapSurfaceTerrainParams tp = {
        .minX = HC_CORE_MIN_X, .maxX = HC_CORE_MAX_X,
        .minZ = HC_CORE_MIN_Z, .maxZ = HC_CORE_MAX_Z,
        .clayGradient = {120.0f, 240.0f, 0.0f, 0.0f},
        .clayColorA = {0.58f, 0.56f, 0.48f},
        .clayColorB = {0.50f, 0.50f, 0.44f},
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

    // 3b. Limestone quarry & royal Hoàng Đạo roads via unified corridor shader.
    if (s_roadsModel.meshCount > 0) {
        const MapSurfaceRoadParams roadParams = MapProp_DefaultStoneRoadParams();
        MapSurface_Begin(s_roadShader, &surfaceState, 0, false);
        MapSurface_SetRoadParams(s_roadShader, &roadParams);
        MapSurface_DrawModel(s_roadsModel, tint, s_roadShader.shader, (Texture2D){0});
        if (s_roadShader.shader.id) EndShaderMode();
    }

    // 4. Overlay aprons
    HcSyncKitContext(false);
    VillageScene_DrawOverlayAndDynamic(&s_scene, s_staticShader, s_batchShader, &surfaceState, 0, useBaked);
    if (s_roadDebris.ready) MapProp_DrawDebrisSystem(&s_roadDebris, eye);

    // 5. Basin ochre-olive grass & foothill broadleaf groves
    MapFoliageGrid_Draw(&s_foliageGrid, eye, s_time, (Vector2){0.66f, 0.46f}, 0.20f);
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.66f, 0.46f}, 0.20f);

    // 6. Sky dome last for Early-Z
    MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentHoCitadelMap(void)
{
    if (!s_ready) return;
    if (s_waterSurf.ready) MapProp_DrawWaterOverlay(&s_waterSurf, s_time);
}

void UnloadHoCitadelMap(void)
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
        s_tiles[i] = (HcTerrainTile){0};
    }
    s_tileCount = 0;
    if (s_hasDem) MapProp_UnloadRegionTerrain(&s_region);
    s_hasDem = false;
    if (s_roadsModel.meshCount > 0) UnloadModel(s_roadsModel);
    s_roadsModel = (Model){0};
    MapProp_UnloadDebrisSystem(&s_roadDebris);
    MapProp_UnloadWaterSurface(&s_waterSurf);
    MapProp_UnloadRockSystem(&s_rocks);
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
