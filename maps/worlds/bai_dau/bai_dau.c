#include "maps/worlds/bai_dau/bai_dau.h"

#include "environment/environment_system.h"
#include "core/resource_manager.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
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
#define MAX_SOLIDS 48
#define DEM_EDGE_LIMIT 1025
#define REGION_TILE_CELLS 40
#define REGION_TREE_LIMIT 18000

typedef struct {
    Color sky;
    Color propTint;
    Color ambient;
    Color sun;
    Vector3 sunDirection;
    float direct;
    float fogNear;
    float fogFar;
} BaiDauLighting;

typedef struct {
    float x, z;
    float width, depth, wallHeight;
    float doorX, doorWidth;
    float windowX, windowWidth;
    bool tiled;
} Hall;

typedef struct {
    float x, z, rx, rz, top;
    bool round;
} Solid;

typedef struct {
    Vector2 a, b;
    float halfWidth;
} Path;

typedef struct {
    Model model;
    float minX, minZ, maxX, maxZ;
} RegionTile;

typedef struct {
    float *heights;
    int cols, rows;
    float minX, minZ, stepX, stepZ;
    float *meshX, *meshZ;
    int meshCols, meshRows;
    RegionTile *tiles;
    int tileCount;
} RegionTerrain;

static const Vector2 kAnchors[BAI_DAU_ANCHOR_COUNT] = {
    [BAI_DAU_CAKE] = {53.0f, 20.0f},
    [BAI_DAU_DINH] = {17.0f, -18.0f},
    [BAI_DAU_TRAINING] = {20.0f, -8.0f},
    [BAI_DAU_WORKSHOP_PORCH] = {-7.0f, -34.0f},
    [BAI_DAU_WORKSHOP_MIRROR] = {-10.0f, -39.0f},
    [BAI_DAU_WORKSHOP_MASK] = {-4.0f, -39.0f},
    [BAI_DAU_STREAM] = {-27.0f, -47.0f},
    [BAI_DAU_GUAVA] = {-51.0f, -75.0f},
    [BAI_DAU_FLUTE] = {-46.0f, -72.0f},
    [BAI_DAU_GAI_1] = {-48.0f, -82.0f},
    [BAI_DAU_GAI_2] = {-43.0f, -80.0f},
    [BAI_DAU_GAI_3] = {-40.0f, -75.0f},
    [BAI_DAU_ENCOUNTER] = {-40.0f, -60.0f},
    [BAI_DAU_RIVER] = {-56.0f, -25.0f},
    [BAI_DAU_OFFERING_STONE] = {-60.0f, -28.0f},
    [BAI_DAU_HOME_YARD] = {18.0f, 40.0f},
    [BAI_DAU_HOME_DOOR] = {20.0f, 37.9f},
    [BAI_DAU_HOME_WINDOW] = {17.8f, 28.95f},
    [BAI_DAU_PROCESSION] = {0.0f, -11.0f},
    [BAI_DAU_INCENSE] = {16.0f, 25.0f},
};

static const Hall kHome = {20.0f, 33.0f, 11.0f, 9.0f, 2.45f, 20.0f, 1.65f, 17.8f, 2.7f, false};
static const Hall kWorkshop = {-7.0f, -39.0f, 12.0f, 9.0f, 2.85f, -7.0f, 2.3f, 0.0f, 0.0f, true};

static const Path kPaths[] = {
    {{53, 20}, {30, 16}, 2.1f}, {{30, 16}, {17, -18}, 2.35f},
    {{17, -18}, {-7, -34}, 1.8f}, {{17, -18}, {-17, -25}, 2.2f},
    {{-17, -25}, {-56, -25}, 2.1f}, {{-17, -25}, {-27, -47}, 1.35f},
    {{-27, -47}, {-40, -60}, 1.4f}, {{-40, -60}, {-51, -75}, 1.25f},
    {{-51, -75}, {-43, -80}, 1.3f}, {{18, 40}, {11, 43}, 1.65f},
    {{11, 43}, {9, 17}, 2.0f}, {{9, 17}, {17, -18}, 2.05f},
    {{30, 16}, {33, 42}, 2.55f}, {{33, 42}, {60, 54}, 2.7f},
    {{60, 54}, {90, 60}, 3.0f}, {{90, 60}, {145, 60}, 3.25f},
};

static const Path kApproach[] = {
    {{90, 60}, {360, 60}, 3.1f}, {{360, 60}, {480, 180}, 3.6f},
    {{480, 180}, {960, 180}, 3.6f}, {{960, 180}, {1020, 120}, 3.6f},
    {{1020, 120}, {1500, 120}, 3.6f}, {{1500, 120}, {1530, 90}, 3.6f},
    {{1530, 90}, {2220, 90}, 3.6f}, {{2220, 90}, {2250, 120}, 3.6f},
    {{2250, 120}, {2400, 120}, 3.6f}, {{2400, 120}, {2460, 180}, 3.6f},
    {{2460, 180}, {2790, 180}, 3.6f}, {{2790, 180}, {2850, 240}, 3.6f},
    {{2850, 240}, {3000.666f, 245.053f}, 3.6f},
};

static const Vector2 kRegionalRiver[] = {
    {-1500, 1020}, {-990, 960}, {-510, 690}, {-300, 600}, {-170, 420}, {-70, 260},
    {0, 165}, {245, 180}, {365, 232}, {480, 330}, {600, 380}, {720, 460},
    {990, 525}, {1200, 510}, {1500, 380}, {1710, 290}, {1920, 215}, {2160, 246},
    {2260, 355}, {2400, 620}, {2400, 820},
};

static const Vector2 kBroadleafPosition[] = {
    {-108, -74}, {-90, -97}, {-84, -69}, {-76, -97}, {-80, -54}, {-71, -84},
    {-39, -99}, {-11, -91}, {6, -88}, {-54, 23}, {-35, 17}, {-33, 56},
    {-37, 73}, {-52, 82}, {-15, 66}, {-2, 59}, {13, 71}, {-76, 74},
};

static const BaiDauLighting kLighting[] = {
    {{155, 178, 181, 255}, {208, 214, 208, 255}, {136, 151, 159, 255}, {255, 217, 168, 255}, {0.80f, -0.31f, -0.52f}, 0.85f, 31.0f, 125.0f},
    {{170, 195, 205, 255}, {250, 244, 218, 255}, {163, 176, 182, 255}, {255, 238, 200, 255}, {0.60f, -0.65f, -0.37f}, 1.0f, 49.0f, 160.0f},
    {{173, 204, 219, 255}, {255, 255, 245, 255}, {180, 196, 194, 255}, {255, 251, 229, 255}, {0.17f, -0.98f, -0.10f}, 1.1f, 66.0f, 193.0f},
    {{159, 189, 198, 255}, {252, 238, 207, 255}, {155, 172, 178, 255}, {255, 225, 175, 255}, {-0.52f, -0.70f, 0.30f}, 1.0f, 48.0f, 180.0f},
    {{154, 123, 118, 255}, {238, 185, 149, 255}, {127, 121, 132, 255}, {255, 170, 109, 255}, {-0.80f, -0.27f, 0.49f}, 0.80f, 27.0f, 137.0f},
    {{44, 56, 72, 255}, {117, 139, 164, 255}, {74, 90, 116, 255}, {133, 163, 205, 255}, {-0.32f, -0.61f, 0.70f}, 0.37f, 23.0f, 110.0f},
    {{34, 45, 54, 255}, {102, 122, 141, 255}, {62, 76, 91, 255}, {115, 133, 150, 255}, {-0.32f, -0.61f, 0.70f}, 0.24f, 17.0f, 86.0f},
};

static const Color kWood = {93, 65, 49, 255};
static const Color kWoodCut = {141, 106, 72, 255};
static const Color kWattle = {153, 126, 86, 255};
static const Color kTile = {125, 65, 46, 255};
static const Color kThatch = {118, 115, 71, 255};
static const Color kBark = {101, 91, 66, 255};
static const Color kStone = {107, 111, 97, 255};
static const Color kBamboo = {108, 128, 63, 255};
static const Color kLeaf = {73, 105, 56, 255};
static const Color kLantern = {225, 153, 74, 255};

static Model s_terrain;
static Texture2D s_terrainGrain;
static RegionTerrain s_region;
static MapTreeSystem s_forest;
static bool s_ready;
static int s_phase = 1;
static float s_time;
static const Hall *s_openHall;
static Vector3 s_focus;
static Camera3D s_camera;
static bool s_cameraValid;
static Texture2D s_hazePuff;
static Solid s_solids[MAX_SOLIDS];
static int s_solidCount;

static float Smooth(float edge0, float edge1, float value)
{
    const float t = Clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float RiverBank(float z)
{
    return -80.0f + 13.0f * cosf((z + 29.0f) * 0.032f);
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

static float TerrainHeight(float x, float z)
{
    const float bank = Smooth(-3.0f, 4.5f, x - RiverBank(z));
    const float hillX = (x + 51.0f) / 35.0f;
    const float hillZ = (z + 77.0f) / 34.0f;
    const float hill = 12.5f * (1.0f - Smooth(0.12f, 1.0f, sqrtf(hillX * hillX + hillZ * hillZ)));
    const float edge = fmaxf(Smooth(48.0f, 88.0f, fabsf(x)), Smooth(47.0f, 91.0f, fabsf(z)));
    const float relief = edge * (0.26f * sinf(x * 0.17f + z * 0.05f) + 0.22f * cosf(z * 0.18f));
    const float streamWidth = 2.5f + 0.7f * sinf(x * 0.19f);
    const float stream = 0.42f * (1.0f - Smooth(0.0f, streamWidth, fabsf(z - StreamZ(x)))) *
                         Smooth(-73.0f, -59.0f, x) * (1.0f - Smooth(-19.0f, -13.0f, x));
    return Lerp(-2.2f, YARD_Y + hill + relief - stream, bank);
}

static uint32_t ReadU32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float ReadF32(const unsigned char *p)
{
    const uint32_t bits = ReadU32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static bool LoadRegionHeights(void)
{
    static const char path[] = "assets/maps/lam_kinh/elevation.bin";
    int size = 0;
    unsigned char *data = LoadFileData(path, &size);
    if (!data) return false;
    if (size < 32 || memcmp(data, "LKDEM1\0\0", 8) != 0) {
        UnloadFileData(data);
        return false;
    }
    const uint32_t cols = ReadU32(data + 8);
    const uint32_t rows = ReadU32(data + 12);
    const float minX = ReadF32(data + 16);
    const float minZ = ReadF32(data + 20);
    const float stepX = ReadF32(data + 24);
    const float stepZ = ReadF32(data + 28);
    if (cols < 2 || cols > DEM_EDGE_LIMIT || rows < 2 || rows > DEM_EDGE_LIMIT ||
        (size_t)size != 32u + 4u * (size_t)cols * (size_t)rows ||
        !isfinite(minX) || !isfinite(minZ) || !isfinite(stepX) || !isfinite(stepZ) ||
        stepX < GRID_STEP || stepZ < GRID_STEP || minX > GRID_MIN_X || minZ > GRID_MIN_Z ||
        minX + (cols - 1) * stepX < GRID_MAX_X || minZ + (rows - 1) * stepZ < GRID_MAX_Z) {
        UnloadFileData(data);
        return false;
    }
    float *heights = MemAlloc(cols * rows * sizeof(float));
    if (!heights) {
        UnloadFileData(data);
        return false;
    }
    for (uint32_t i = 0; i < cols * rows; ++i) {
        heights[i] = ReadF32(data + 32u + 4u * i);
        if (!isfinite(heights[i])) {
            MemFree(heights);
            UnloadFileData(data);
            return false;
        }
    }
    UnloadFileData(data);
    s_region.heights = heights;
    s_region.cols = (int)cols;
    s_region.rows = (int)rows;
    s_region.minX = minX;
    s_region.minZ = minZ;
    s_region.stepX = stepX;
    s_region.stepZ = stepZ;
    return true;
}

static float DemHeight(float x, float z)
{
    const float u = Clamp((x - s_region.minX) / s_region.stepX, 0.0f, s_region.cols - 1);
    const float v = Clamp((z - s_region.minZ) / s_region.stepZ, 0.0f, s_region.rows - 1);
    const int c = (int)fminf(floorf(u), s_region.cols - 2);
    const int r = (int)fminf(floorf(v), s_region.rows - 2);
    const float *h = s_region.heights + r * s_region.cols + c;
    const float north = Lerp(h[0], h[1], u - c);
    const float south = Lerp(h[s_region.cols], h[s_region.cols + 1], u - c);
    return Lerp(north, south, v - r);
}

static float DemWeight(float x, float z)
{
    return s_region.heights ? fmaxf(Smooth(96.0f, 226.0f, fabsf(x)), Smooth(90.0f, 221.0f, fabsf(z))) : 0.0f;
}

static float BlendedHeight(float x, float z)
{
    const float regional = DemWeight(x, z);
    if (regional >= 1.0f) return DemHeight(x, z);
    const float village = TerrainHeight(x, z);
    return regional > 0.0f ? Lerp(village, DemHeight(x, z), regional) : village;
}

static int AxisInterval(const float *points, int count, float value)
{
    int first = 0;
    int last = count - 1;
    while (last - first > 1) {
        const int center = (first + last) / 2;
        if (value < points[center]) last = center;
        else first = center;
    }
    return first;
}

bool SampleGroundSurfaceLamKinhMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    const float u = Clamp((x - GRID_MIN_X) / GRID_STEP, 0.0f, GRID_COLS - 1);
    const float v = Clamp((z - GRID_MIN_Z) / GRID_STEP, 0.0f, GRID_ROWS - 1);
    const int column = (int)fminf(floorf(u), GRID_COLS - 2);
    const int row = (int)fminf(floorf(v), GRID_ROWS - 2);
    float x0 = GRID_MIN_X + column * GRID_STEP;
    float z0 = GRID_MIN_Z + row * GRID_STEP;
    float stepX = GRID_STEP;
    float stepZ = GRID_STEP;
    if (s_region.meshX && (x < GRID_MIN_X || x > GRID_MAX_X || z < GRID_MIN_Z || z > GRID_MAX_Z)) {
        const int col = AxisInterval(s_region.meshX, s_region.meshCols, x);
        const int line = AxisInterval(s_region.meshZ, s_region.meshRows, z);
        x0 = s_region.meshX[col];
        z0 = s_region.meshZ[line];
        stepX = s_region.meshX[col + 1] - x0;
        stepZ = s_region.meshZ[line + 1] - z0;
    }
    const float fx = Clamp((x - x0) / stepX, 0.0f, 1.0f);
    const float fz = Clamp((z - z0) / stepZ, 0.0f, 1.0f);
    float y, dx, dz;
    // Match the diagonal and winding of the terrain mesh.
    if (fx + fz <= 1.0f) {
        const float origin = BlendedHeight(x0, z0);
        dx = BlendedHeight(x0 + stepX, z0) - origin;
        dz = BlendedHeight(x0, z0 + stepZ) - origin;
        y = origin + fx * dx + fz * dz;
    } else {
        const float corner = BlendedHeight(x0 + stepX, z0 + stepZ);
        dx = corner - BlendedHeight(x0, z0 + stepZ);
        dz = corner - BlendedHeight(x0 + stepX, z0);
        y = corner + (fx - 1.0f) * dx + (fz - 1.0f) * dz;
    }
    if (outPosition) *outPosition = (Vector3){x, y, z};
    if (outNormal) *outNormal = Vector3Normalize((Vector3){-dx / stepX, 1.0f, -dz / stepZ});
    return true;
}

float GetGroundHeightLamKinhMap(float x, float z)
{
    Vector3 position;
    SampleGroundSurfaceLamKinhMap(x, z, &position, NULL);
    return position.y;
}

bool GetWaterInfoLamKinhMap(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    const bool villageRiver = x >= GRID_MIN_X && x <= RiverBank(z) + GRID_STEP && z >= GRID_MIN_Z && z <= GRID_MAX_Z;
    if (!villageRiver && (!s_region.heights || RegionalRiverDistance(x, z) > 114.0f)) return false;
    const float surface = villageRiver ? WATER_Y : REGIONAL_WATER_Y;
    const float depth = surface - GetGroundHeightLamKinhMap(x, z);
    if (depth <= 0.0f) return false;
    if (outSurfaceY) *outSurfaceY = surface;
    if (outWaterDepth) *outWaterDepth = depth;
    return true;
}

static Vector3 Grounded(float x, float z)
{
    return (Vector3){x, GetGroundHeightLamKinhMap(x, z), z};
}

Vector3 BaiDau_GetAnchor(BaiDauAnchor anchor)
{
    if (anchor < 0 || anchor >= BAI_DAU_ANCHOR_COUNT) anchor = BAI_DAU_HOME_YARD;
    return Grounded(kAnchors[anchor].x, kAnchors[anchor].y);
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
    return ColorTint(color, kLighting[s_phase].propTint);
}

static float PathCoverage(const Path *paths, size_t count, float x, float z)
{
    const Vector2 p = {x, z};
    float coverage = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const Path *path = &paths[i];
        const float distance = PointSegmentDistance(p, path->a, path->b);
        coverage = fmaxf(coverage, 1.0f - Smooth(path->halfWidth - 0.7f, path->halfWidth + 1.2f, distance));
    }
    return coverage;
}

static Color LandColor(float x, float y, float z)
{
    const float grain = 0.5f + 0.21f * sinf(x * 0.29f + z * 0.21f) + 0.17f * cosf(z * 0.47f - x * 0.16f);
    Color color = ColorLerp((Color){95, 114, 70, 255}, (Color){136, 148, 94, 255}, grain);
    color = ColorLerp(color, (Color){131, 130, 104, 255}, Smooth(4.0f, 14.0f, y) * 0.69f);
    const float stream = (1.0f - Smooth(0.6f, 3.1f, fabsf(z - StreamZ(x)))) *
                         Smooth(-71.0f, -58.0f, x) * (1.0f - Smooth(-17.0f, -12.0f, x));
    color = ColorLerp(color, (Color){165, 154, 125, 255}, stream);
    const float yard = (1.0f - Smooth(8.0f, 15.0f, fabsf(x - 15.0f))) *
                       (1.0f - Smooth(5.0f, 15.0f, fabsf(z + 11.0f)));
    float road = fmaxf(PathCoverage(kPaths, sizeof(kPaths) / sizeof(kPaths[0]), x, z), yard * 0.76f);
    const float southRoad = Smooth(34.0f, 88.0f, z);
    color = ColorLerp(color, ColorLerp((Color){167, 143, 103, 255}, (Color){153, 96, 72, 255}, southRoad), road);
    const float rice = Smooth(64.0f, 79.0f, x) * (1.0f - Smooth(80.0f, 106.0f, fabsf(z)));
    const float rows = Smooth(0.05f, 0.93f, 0.5f + 0.5f * sinf((z + 0.037f * x) * 0.51f));
    color = ColorLerp(color, ColorLerp((Color){110, 119, 66, 255}, (Color){141, 152, 66, 255}, rows), rice);
    const float beach = 1.0f - Smooth(0.2f, 9.2f, x - RiverBank(z));
    return ColorLerp(color, (Color){166, 146, 112, 255}, beach * 0.91f);
}

static Color RegionColor(float x, float y, float z)
{
    const float grain = 0.50f + 0.19f * sinf(x * 0.083f + z * 0.024f) + 0.21f * cosf(z * 0.046f - x * 0.033f);
    const float upland = Smooth(40.0f, 135.0f, y);
    const float stone = Smooth(170.0f, 390.0f, y);
    Color color = ColorLerp((Color){96, 111, 72, 255}, (Color){124, 140, 83, 255}, grain);
    color = ColorLerp(color, (Color){67, 103, 66, 255}, upland * 0.69f);
    color = ColorLerp(color, (Color){102, 111, 94, 255}, stone * 0.68f);
    return ColorLerp(color, (Color){138, 127, 98, 255}, 0.46f * (1.0f - Smooth(-21.0f, -1.0f, y)));
}

static bool InsideVillageTerrain(float x, float z)
{
    return x >= GRID_MIN_X && x <= GRID_MAX_X && z >= GRID_MIN_Z && z <= GRID_MAX_Z;
}

static Model CreateGroundMesh(const float *xs, int cols, const float *zs, int rows, bool region)
{
    Mesh mesh = {0};
    mesh.vertexCount = rows * cols;
    mesh.triangleCount = 2 * (rows - 1) * (cols - 1);
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    if (!region) mesh.normals = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || (!region && !mesh.normals) || !mesh.colors || !mesh.indices) {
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
            const float y = BlendedHeight(x, z);
            const float blend = DemWeight(x, z);
            Color color = blend < 1.0f ? ColorLerp(LandColor(x, y, z), RegionColor(x, y, z), blend) : RegionColor(x, y, z);
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = y;
            mesh.vertices[i * 3 + 2] = z;
            mesh.texcoords[i * 2] = x / 5.4f;
            mesh.texcoords[i * 2 + 1] = z / 5.4f;
            if (mesh.normals) {
                const float right = BlendedHeight(x + 0.75f, z) - BlendedHeight(x - 0.75f, z);
                const float down = BlendedHeight(x, z + 0.75f) - BlendedHeight(x, z - 0.75f);
                const Vector3 normal = Vector3Normalize((Vector3){-right, 1.5f, -down});
                mesh.normals[i * 3] = normal.x;
                mesh.normals[i * 3 + 1] = normal.y;
                mesh.normals[i * 3 + 2] = normal.z;
                const float shaded = Clamp(Vector3DotProduct(normal, (Vector3){0.49f, 0.70f, -0.51f}), 0.0f, 1.0f);
                color = ColorLerp(ColorTint(color, (Color){199, 211, 216, 255}), color, shaded);
            }
            mesh.colors[i * 4] = color.r;
            mesh.colors[i * 4 + 1] = color.g;
            mesh.colors[i * 4 + 2] = color.b;
            mesh.colors[i * 4 + 3] = 255;
        }
    }
    unsigned short *index = mesh.indices;
    for (int row = 0; row < rows - 1; ++row) {
        for (int col = 0; col < cols - 1; ++col) {
            if (region && InsideVillageTerrain(0.5f * (xs[col] + xs[col + 1]), 0.5f * (zs[row] + zs[row + 1]))) continue;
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

static Texture2D CreateTerrainGrain(void)
{
    Image source = LoadImage("assets/textures/grass_ground_diffuse.png");
    if (!source.data) return (Texture2D){0};
    Color *texels = LoadImageColors(source);
    Texture2D texture = {0};
    if (texels) {
        const int count = source.width * source.height;
        float mean = 0.0f;
        for (int i = 0; i < count; ++i)
            mean += 0.23f * texels[i].r + 0.63f * texels[i].g + 0.14f * texels[i].b;
        mean /= count;
        for (int i = 0; i < count; ++i) {
            const float luma = 0.23f * texels[i].r + 0.63f * texels[i].g + 0.14f * texels[i].b;
            const unsigned char grain = (unsigned char)Clamp(239.0f + 0.65f * (luma - mean), 181.0f, 255.0f);
            texels[i] = (Color){grain, grain, grain, 255};
        }
        Image detail = {texels, source.width, source.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        texture = LoadTextureFromImage(detail);
        UnloadImageColors(texels);
        if (texture.id) {
            GenTextureMipmaps(&texture);
            SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
            SetTextureWrap(texture, TEXTURE_WRAP_REPEAT);
        }
    }
    UnloadImage(source);
    return texture;
}

static Model CreateTerrain(void)
{
    float xs[GRID_COLS];
    float zs[GRID_ROWS];
    for (int i = 0; i < GRID_COLS; ++i) xs[i] = GRID_MIN_X + i * GRID_STEP;
    for (int i = 0; i < GRID_ROWS; ++i) zs[i] = GRID_MIN_Z + i * GRID_STEP;
    return CreateGroundMesh(xs, GRID_COLS, zs, GRID_ROWS, false);
}

static float *CreateRegionAxis(float min, float step, int count, float localMin, int localCount, int *outCount)
{
    float *axis = MemAlloc((unsigned int)(count + localCount) * sizeof(float));
    if (!axis) return NULL;
    const float localMax = localMin + (localCount - 1) * GRID_STEP;
    int cursor = 0;
    for (int i = 0; i < count && min + i * step < localMin; ++i) axis[cursor++] = min + i * step;
    for (int i = 0; i < localCount; ++i) axis[cursor++] = localMin + i * GRID_STEP;
    for (int i = 0; i < count; ++i) {
        const float coordinate = min + i * step;
        if (coordinate > localMax) axis[cursor++] = coordinate;
    }
    *outCount = cursor;
    return axis;
}

static void UnloadRegion(void)
{
    for (int i = 0; i < s_region.tileCount; ++i) UnloadModel(s_region.tiles[i].model);
    MemFree(s_region.tiles);
    MemFree(s_region.meshX);
    MemFree(s_region.meshZ);
    MemFree(s_region.heights);
    s_region = (RegionTerrain){0};
}

static bool CreateRegion(void)
{
    if (!LoadRegionHeights()) return false;
    s_region.meshX = CreateRegionAxis(s_region.minX, s_region.stepX, s_region.cols, GRID_MIN_X, GRID_COLS, &s_region.meshCols);
    s_region.meshZ = CreateRegionAxis(s_region.minZ, s_region.stepZ, s_region.rows, GRID_MIN_Z, GRID_ROWS, &s_region.meshRows);
    if (!s_region.meshX || !s_region.meshZ) return false;
    const int colTiles = (s_region.meshCols - 2) / REGION_TILE_CELLS + 1;
    const int rowTiles = (s_region.meshRows - 2) / REGION_TILE_CELLS + 1;
    s_region.tiles = MemAlloc((unsigned int)(colTiles * rowTiles) * sizeof(RegionTile));
    if (!s_region.tiles) return false;
    for (int r = 0; r < s_region.meshRows - 1; r += REGION_TILE_CELLS) {
        for (int c = 0; c < s_region.meshCols - 1; c += REGION_TILE_CELLS) {
            const int width = (int)fminf(REGION_TILE_CELLS + 1, s_region.meshCols - c);
            const int height = (int)fminf(REGION_TILE_CELLS + 1, s_region.meshRows - r);
            const float *xs = s_region.meshX + c;
            const float *zs = s_region.meshZ + r;
            if (InsideVillageTerrain(xs[0], zs[0]) && InsideVillageTerrain(xs[width - 1], zs[height - 1])) continue;
            Model model = CreateGroundMesh(xs, width, zs, height, true);
            if (model.meshCount == 0) return false;
            s_region.tiles[s_region.tileCount++] = (RegionTile){
                .model = model,
                .minX = xs[0], .maxX = xs[width - 1],
                .minZ = zs[0], .maxZ = zs[height - 1],
            };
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
    const Vector2 point = {x, z};
    for (size_t i = 0; i < sizeof(kApproach) / sizeof(kApproach[0]); ++i)
        if (PointSegmentDistance(point, kApproach[i].a, kApproach[i].b) < clearance) return true;
    return false;
}

static void AddForestTree(MapTreePlacement *trees, int *count, float x, float z, uint32_t seed, bool authored)
{
    if (*count >= REGION_TREE_LIMIT) return;
    Vector3 ground, normal;
    SampleGroundSurfaceLamKinhMap(x, z, &ground, &normal);
    if (ground.y < -6.5f || (authored && ground.y < WATER_Y) || normal.y < 0.70f || OnApproach(x, z, 9.0f)) return;
    const float variant = UnitHash(seed);
    const float scale = 0.67f + 0.48f * UnitHash(seed + 183u);
    const float heightScale = 0.89f + 0.38f * UnitHash(seed + 61u);
    MapTreeArchetype type = MAP_TREE_MEADOW_OAK;
    if (ground.y > 55.0f && variant > 0.63f) type = MAP_TREE_ANCIENT_PINE;
    else if (!authored && variant < 0.25f) type = MAP_TREE_BAMBOO;
    trees[(*count)++] = (MapTreePlacement){
        .position = ground,
        .scaleXZ = scale,
        .scaleY = scale * heightScale,
        .rotationDeg = variant * 360.0f,
        .phase = UnitHash(seed + 1723u),
        .canopyTint = ColorLerp((Color){175, 198, 145, 255}, (Color){227, 241, 179, 255}, variant),
        .archetype = type,
    };
}

static void CreateForest(void)
{
    MapTreePlacement *trees = MemAlloc(REGION_TREE_LIMIT * sizeof(MapTreePlacement));
    if (!trees) return;
    int count = 0;
    for (size_t i = 0; i < sizeof(kBroadleafPosition) / sizeof(kBroadleafPosition[0]); ++i)
        AddForestTree(trees, &count, kBroadleafPosition[i].x, kBroadleafPosition[i].y, (uint32_t)i + 77u, true);
    for (size_t i = 0; i < sizeof(kBambooGroves) / sizeof(kBambooGroves[0]); ++i) {
        for (int stem = 0; stem < 3; ++stem) {
            const uint32_t seed = (uint32_t)(i * 113u + stem * 19u + 5053u);
            const float x = kBambooGroves[i].x + 1.8f * (UnitHash(seed + 73u) - 0.5f);
            const float z = kBambooGroves[i].y + 1.8f * (UnitHash(seed + 26u) - 0.5f);
            Vector3 ground;
            if (!SampleFertileGround(x, z, &ground)) continue;
            trees[count++] = (MapTreePlacement){
                .position = ground,
                .scaleXZ = 0.70f + 0.23f * UnitHash(seed + 87u),
                .scaleY = 0.84f + 0.36f * UnitHash(seed + 139u),
                .rotationDeg = 360.0f * UnitHash(seed),
                .phase = UnitHash(seed + 805u),
                .canopyTint = {191, 222, 157, 255},
                .archetype = MAP_TREE_BAMBOO,
            };
        }
    }

    if (s_region.heights) {
        // Denser forest near the valley and approach, with wider spacing across the regional ridges.
        for (int row = 0; row <= 74; ++row) {
            for (int col = 0; col <= 173; ++col) {
                const uint32_t seed = (uint32_t)(row * 191 + col + 3401);
                if (UnitHash(seed) < 0.29f) continue;
                const float x = -675.0f + 24.0f * col + 22.0f * (UnitHash(seed + 771u) - 0.5f);
                const float z = -1110.0f + 24.0f * row + 22.0f * (UnitHash(seed + 419u) - 0.5f);
                if (InsideVillageTerrain(x, z) || (x > 2825.0f && x < 3100.0f && z > 130.0f && z < 400.0f)) continue;
                AddForestTree(trees, &count, x, z, seed, false);
            }
        }
        for (int r = 1; r < s_region.rows; r += 5) {
            for (int c = 1; c < s_region.cols; c += 5) {
                const uint32_t seed = (uint32_t)(r * s_region.cols + c + 13209);
                if (UnitHash(seed) < 0.31f) continue;
                const float x = s_region.minX + s_region.stepX * c + 77.0f * (UnitHash(seed + 112u) - 0.5f);
                const float z = s_region.minZ + s_region.stepZ * r + 77.0f * (UnitHash(seed + 592u) - 0.5f);
                if (x >= -750.0f && x <= 3500.0f && z >= -1160.0f && z <= 710.0f) continue;
                AddForestTree(trees, &count, x, z, seed, false);
            }
        }
    }
    s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 370.0f);
    MemFree(trees);
}

// Optional GLB kit pieces under assets/models/architecture/. A missing file
// keeps the procedural geometry. Models are owned by ResourceManager (never unloaded here).
typedef enum {
    ARCH_DOOR_LEAF, ARCH_SHUTTER_BAMBOO, ARCH_DINH, ARCH_DINH_ALTAR, ARCH_COUNT
} ArchAsset;

static const char *const kArchNames[ARCH_COUNT] = {
    "door_leaf", "shutter_bamboo_closed", "dinh", "dinh_altar_table",
};
static Model s_arch[ARCH_COUNT];

static void LoadArchModels(void)
{
    for (int i = 0; i < ARCH_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/models/architecture/%s.glb", kArchNames[i]);
        s_arch[i] = FileExists(path) ? ResourceManager_LoadModel(path) : (Model){0};
    }
}

static bool DrawArch(ArchAsset id, Vector3 at, float heading, Vector3 scale)
{
    if (s_arch[id].meshCount == 0) return false;
    DrawModelEx(s_arch[id], at, (Vector3){0, 1, 0}, heading, scale, PhaseColor(WHITE));
    return true;
}

// Seamless village textures (assets/textures/village/). UVs are in world meters so the
// pattern keeps its scale on every piece. A missing file keeps the flat colour.
typedef enum { TEX_WALL, TEX_THATCH, TEX_TILE, TEX_PLANK, TEX_MAT, TEX_COUNT } VillageTex;
static const char *const kTexNames[TEX_COUNT] = {"wall_wattle", "roof_thatch", "roof_tile", "wood_plank", "woven_mat"};
static const float kTexMeters[TEX_COUNT] = {1.6f, 1.4f, 1.2f, 1.3f, 1.0f};
static Texture2D s_tex[TEX_COUNT];

static void LoadVillageTextures(void)
{
    for (int i = 0; i < TEX_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/textures/village/%s.png", kTexNames[i]);
        s_tex[i] = FileExists(path)
            ? ResourceManager_LoadTextureVariant(path, true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT)
            : (Texture2D){0};
    }
}

static int TexForColor(Color c)
{
    if (ColorIsEqual(c, kWattle)) return TEX_WALL;
    if (ColorIsEqual(c, kWood) || ColorIsEqual(c, kWoodCut)) return TEX_PLANK;
    return -1;
}

static void TexVert(Vector3 p, int axis, float inv)
{
    // axis 0: front/back (x,y), 1: sides (z,y), 2: top (x,z)
    const float u = (axis == 1 ? p.z : p.x) * inv;
    const float v = (axis == 2 ? p.z : p.y) * inv;
    rlTexCoord2f(u, v);
    rlVertex3f(p.x, p.y, p.z);
}

static void TexBox(int tex, float x, float y, float z, float w, float h, float d, Color tint)
{
    const float x0 = x - w * 0.5f, x1 = x + w * 0.5f, y0 = y, y1 = y + h, z0 = z - d * 0.5f, z1 = z + d * 0.5f;
    const float inv = 1.0f / kTexMeters[tex];
    rlSetTexture(s_tex[tex].id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    const Vector3 f[6][4] = {
        {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}},
        {{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}},
        {{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}},
        {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}},
        {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}},
    };
    static const int axes[5] = {0, 0, 1, 1, 2};
    for (int i = 0; i < 5; ++i)
        for (int k = 0; k < 4; ++k) TexVert(f[i][k], axes[i], inv);
    rlEnd();
    rlSetTexture(0);
}

static void TexTri(int tex, int axis, Vector3 a, Vector3 b, Vector3 c, Color tint)
{
    const float inv = 1.0f / kTexMeters[tex];
    rlSetTexture(s_tex[tex].id);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    TexVert(a, axis, inv);
    TexVert(b, axis, inv);
    TexVert(c, axis, inv);
    rlEnd();
    rlSetTexture(0);
}

static void Box(float x, float y, float z, float w, float h, float d, Color color)
{
    const int tex = TexForColor(color);
    if (tex >= 0 && s_tex[tex].id != 0) {
        // The scanned wall texture is very saturated; pull it toward earth before lighting.
        const Color base = tex == TEX_WALL ? (Color){206, 190, 164, 255} : (Color){222, 210, 198, 255};
        TexBox(tex, x, y, z, w, h, d, PhaseColor(base));
        return;
    }
    DrawCube((Vector3){x, y + h * 0.5f, z}, w, h, d, PhaseColor(color));
}

static void Post(Vector3 a, Vector3 b, float bottom, float top, Color color)
{
    DrawCylinderEx(a, b, bottom, top, 7, PhaseColor(color));
}

static void Boulder(Vector3 ground, float size, Color color)
{
    Vector3 peak = Vector3Add(ground, (Vector3){-0.17f * size, size * 0.69f, 0.1f * size});
    DrawCylinderEx(ground, peak, size, size * 0.56f, 7, PhaseColor(color));
}

static void AddSolid(float x, float z, float rx, float rz, float top, bool round)
{
    if (rx > 0.0f && rz > 0.0f && s_solidCount < MAX_SOLIDS)
        s_solids[s_solidCount++] = (Solid){x, z, rx, rz, top, round};
}

// Hand-laid river-stone footing: a run of uneven cobbles instead of one smooth slab.
static void StoneRun(float x0, float z0, float x1, float z1)
{
    const float len = hypotf(x1 - x0, z1 - z0);
    if (len < 0.2f) return;
    const int n = (int)ceilf(len / 0.55f);
    for (int i = 0; i < n; ++i) {
        const float t = (i + 0.5f) / n;
        const unsigned h = (unsigned)(i * 2654435761u + (unsigned)(x0 * 31.0f) * 97u + (unsigned)(z0 * 17.0f) * 193u);
        const float jit = (float)(h % 100u) / 100.0f;
        const float height = 0.22f + 0.12f * jit;
        const float cell = len / n;
        const bool alongX = fabsf(x1 - x0) > fabsf(z1 - z0);
        const float cx = x0 + (x1 - x0) * t, cz = z0 + (z1 - z0) * t;
        const float tone = -0.18f + 0.30f * (float)((h >> 8) % 100u) / 100.0f;
        Box(cx, YARD_Y - 0.04f, cz, alongX ? cell * 0.96f : 0.30f + 0.04f * jit, height + 0.04f,
            alongX ? 0.30f + 0.04f * jit : cell * 0.96f, ColorBrightness(kStone, tone));
    }
}

static void PlinthRing(float x, float z, float w, float d, float doorLeft, float doorRight)
{
    const float xm = x - w * 0.5f - 0.04f, xp = x + w * 0.5f + 0.04f;
    const float zm = z - d * 0.5f - 0.04f, zp = z + d * 0.5f + 0.04f;
    StoneRun(xm, zm, xp, zm);
    StoneRun(xm, zm, xm, zp);
    StoneRun(xp, zm, xp, zp);
    if (doorRight > doorLeft) {
        StoneRun(xm, zp, doorLeft, zp);
        StoneRun(doorRight, zp, xp, zp);
    } else StoneRun(xm, zp, xp, zp);
}

static void CornerPosts(float x, float z, float w, float d, float h)
{
    const float xs[2] = {x - w * 0.5f, x + w * 0.5f}, zs[2] = {z - d * 0.5f, z + d * 0.5f};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            Box(xs[i], YARD_Y, zs[j], 0.24f, h + 0.14f, 0.24f, kWood);
            Box(xs[i], YARD_Y + h + 0.14f, zs[j], 0.30f, 0.07f, 0.30f, kWoodCut);
        }
}

static void Wall(float x, float z, float w, float d, float h, bool build)
{
    if (w <= 0.0f || d <= 0.0f) return;
    if (build) AddSolid(x, z, w * 0.5f, d * 0.5f, YARD_Y + h, false);
    else {
        Box(x, YARD_Y, z, w, h, d, kWattle);
        Box(x, YARD_Y, z, w + 0.035f, 0.11f, d + 0.035f, kWood);
        if (h > 0.35f)
            Box(x, YARD_Y + h - 0.11f, z, w + 0.044f, 0.11f, d + 0.044f, kWoodCut);
        if (w > 1.10f && d < 0.24f) {
            const int bays = (int)ceilf(w / 1.15f);
            for (int i = 0; i <= bays; ++i)
                Box(x - w * 0.5f + w * i / bays, YARD_Y, z, 0.085f, h, d + 0.045f, kWoodCut);
        }
        if (d > 1.10f && w < 0.24f) {
            const int bays = (int)ceilf(d / 1.15f);
            for (int i = 0; i <= bays; ++i)
                Box(x, YARD_Y, z - d * 0.5f + d * i / bays, w + 0.045f, h, 0.085f, kWoodCut);
        }
    }
}

static void Roof(float x, float y, float z, float w, float d, float rise, Color color)
{
    const Vector3 southLeft = {x - w * 0.5f, y, z + d * 0.5f};
    const Vector3 southRight = {x + w * 0.5f, y, z + d * 0.5f};
    const Vector3 northLeft = {x - w * 0.5f, y, z - d * 0.5f};
    const Vector3 northRight = {x + w * 0.5f, y, z - d * 0.5f};
    const Vector3 ridgeLeft = {x - w * 0.44f, y + rise, z};
    const Vector3 ridgeRight = {x + w * 0.44f, y + rise, z};
    const Color shaded = PhaseColor(ColorTint(color, (Color){213, 215, 222, 255}));
    const Color facing = PhaseColor(color);
    const int tex = ColorIsEqual(color, kTile) ? TEX_TILE : TEX_THATCH;
    const bool textured = s_tex[tex].id != 0;
    if (textured) {
        const Color lit = PhaseColor(WHITE);
        const Color dark = PhaseColor((Color){213, 215, 222, 255});
        TexTri(tex, 2, southLeft, southRight, ridgeLeft, lit);
        TexTri(tex, 2, southRight, ridgeRight, ridgeLeft, lit);
        TexTri(tex, 2, northRight, northLeft, ridgeRight, dark);
        TexTri(tex, 2, northLeft, ridgeLeft, ridgeRight, dark);
        TexTri(tex, 1, northLeft, southLeft, ridgeLeft, dark);
        TexTri(tex, 1, southRight, northRight, ridgeRight, dark);
    } else {
        DrawTriangle3D(southLeft, southRight, ridgeLeft, facing);
        DrawTriangle3D(southRight, ridgeRight, ridgeLeft, facing);
        DrawTriangle3D(northRight, northLeft, ridgeRight, shaded);
        DrawTriangle3D(northLeft, ridgeLeft, ridgeRight, shaded);
        DrawTriangle3D(northLeft, southLeft, ridgeLeft, shaded);
        DrawTriangle3D(southRight, northRight, ridgeRight, shaded);
    }
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    if (!textured && Vector3DistanceSqr(eye, (Vector3){x, y, z}) < 92.0f * 92.0f) {
        const int rows = (int)Clamp(d * 0.86f, 3.0f, 11.0f);
        const Color lap = ColorTint(color, (Color){176, 174, 157, 255});
        for (int i = 1; i < rows; ++i) {
            const float t = (float)i / rows;
            Vector3 sl = Vector3Lerp(southLeft, ridgeLeft, t);
            Vector3 sr = Vector3Lerp(southRight, ridgeRight, t);
            Vector3 nl = Vector3Lerp(northLeft, ridgeLeft, t);
            Vector3 nr = Vector3Lerp(northRight, ridgeRight, t);
            sl.y += 0.018f; sr.y += 0.018f;
            nl.y += 0.018f; nr.y += 0.018f;
            Post(sl, sr, 0.034f, 0.034f, lap);
            Post(nl, nr, 0.034f, 0.034f, lap);
        }
    }
    Post(ridgeLeft, ridgeRight, 0.10f, 0.10f, color);
    Post(southLeft, southRight, 0.08f, 0.08f, kWood);
    Post(northLeft, northRight, 0.08f, 0.08f, kWood);
    {
        // Fascia boards and exposed rafter tails give the eave a visible thickness.
        const Vector3 eye2 = s_cameraValid ? s_camera.position : s_focus;
        if (Vector3DistanceSqr(eye2, (Vector3){x, y, z}) < 110.0f * 110.0f && w > 2.0f) {
            Box(x, y - 0.16f, z + d * 0.5f, w, 0.15f, 0.07f, kWood);
            Box(x, y - 0.16f, z - d * 0.5f, w, 0.15f, 0.07f, kWood);
            const int tails = (int)(w / 0.6f);
            for (int i = 0; i <= tails; ++i) {
                const float tx = x - w * 0.5f + w * i / (float)tails;
                Box(tx, y - 0.20f, z + d * 0.5f - 0.12f, 0.08f, 0.09f, 0.34f, kWoodCut);
                Box(tx, y - 0.20f, z - d * 0.5f + 0.12f, 0.08f, 0.09f, 0.34f, kWoodCut);
            }
            Box(x - w * 0.5f, y - 0.16f, z, 0.07f, 0.15f, d, kWood);
            Box(x + w * 0.5f, y - 0.16f, z, 0.07f, 0.15f, d, kWood);
        }
    }
}

static void HallShell(const Hall *hall, bool build)
{
    const float xm = hall->x - hall->width * 0.5f;
    const float xp = hall->x + hall->width * 0.5f;
    const float zm = hall->z - hall->depth * 0.5f;
    const float zp = hall->z + hall->depth * 0.5f;
    const float doorLeft = hall->doorX - hall->doorWidth * 0.5f;
    const float doorRight = hall->doorX + hall->doorWidth * 0.5f;
    const bool open = !build && s_openHall == hall;
    const float lowWall = open ? 0.74f : hall->wallHeight;

    if (!build) Box(hall->x, YARD_Y - 0.04f, hall->z, hall->width, 0.08f, hall->depth, kWoodCut);
    Wall(xm, hall->z, 0.18f, hall->depth, hall->wallHeight, build);
    Wall(xp, hall->z, 0.18f, hall->depth, lowWall, build);
    Wall((xm + doorLeft) * 0.5f, zp, doorLeft - xm, 0.18f, lowWall, build);
    Wall((xp + doorRight) * 0.5f, zp, xp - doorRight, 0.18f, lowWall, build);

    if (hall->windowWidth > 0.0f && !build) {
        const float left = hall->windowX - hall->windowWidth * 0.5f;
        const float right = hall->windowX + hall->windowWidth * 0.5f;
        Wall((xm + left) * 0.5f, zm, left - xm, 0.18f, hall->wallHeight, false);
        Wall((xp + right) * 0.5f, zm, xp - right, 0.18f, hall->wallHeight, false);
        Wall(hall->windowX, zm, hall->windowWidth, 0.18f, 0.94f, false);
        Box(hall->windowX, YARD_Y + 1.97f, zm, hall->windowWidth + 0.24f, hall->wallHeight - 1.97f, 0.18f, kWattle);
        Box(hall->windowX, YARD_Y + 0.94f, zm, hall->windowWidth + 0.23f, 0.10f, 0.42f, kWood);
        Box(left - 0.13f, YARD_Y + 1.04f, zm - 0.08f, 0.20f, 0.91f, 0.22f, kWoodCut);
        if (!open)
            DrawArch(ARCH_SHUTTER_BAMBOO, (Vector3){hall->windowX, YARD_Y + 0.94f, zm - 0.04f}, 180.0f,
                     (Vector3){hall->windowWidth / 2.7f, 1.0f, 1.0f});
    } else {
        Wall(hall->x, zm, hall->width, 0.18f, hall->wallHeight, build);
    }

    if (build) return;
    PlinthRing(hall->x, hall->z, hall->width, hall->depth, doorLeft, doorRight);
    CornerPosts(hall->x, hall->z, hall->width, hall->depth, hall->wallHeight);
    // Door frame: two jambs, a heavy lintel and a worn stone threshold.
    Box(doorLeft - 0.07f, YARD_Y, zp, 0.16f, 2.15f, 0.24f, kWood);
    Box(doorRight + 0.07f, YARD_Y, zp, 0.16f, 2.15f, 0.24f, kWood);
    Box(hall->doorX, YARD_Y + 2.12f, zp, hall->doorWidth + 0.34f, 0.15f, 0.26f, kWoodCut);
    Box(hall->doorX, YARD_Y - 0.03f, zp + 0.06f, hall->doorWidth + 0.2f, 0.10f, 0.50f, ColorBrightness(kStone, 0.1f));
    if (!open) {
        DrawArch(ARCH_DOOR_LEAF,
                 (Vector3){doorLeft + 0.05f, YARD_Y, zp - 0.12f - hall->doorWidth * 0.5f}, 90.0f,
                 (Vector3){hall->doorWidth / 1.65f, 1.0f, 1.0f});
        Box(hall->doorX, YARD_Y + 2.15f, zp, hall->doorWidth + 0.23f, hall->wallHeight - 2.15f, 0.18f, kWood);
        Roof(hall->x, YARD_Y + hall->wallHeight, hall->z, hall->width + 1.4f, hall->depth + 1.6f, 1.55f,
             hall->tiled ? kTile : kThatch);
    }
}

static void DrawLamp(float x, float y, float z)
{
    Box(x, y, z, 0.23f, 0.08f, 0.23f, kWood);
    DrawCube((Vector3){x, y + 0.22f, z}, 0.15f, 0.27f, 0.15f, s_phase > 3 ? kLantern : PhaseColor(kLantern));
    Box(x, y + 0.35f, z, 0.23f, 0.08f, 0.23f, kWood);
}

static void DrawHouse(void)
{
    HallShell(&kHome, false);
    for (int i = 0; i < 3; ++i) {
        const float x = 19.0f + i * 1.65f;
        Box(x, YARD_Y + 0.17f, 31.0f, 0.90f, 0.20f, 2.1f, kWoodCut);
        Box(x, YARD_Y + 0.37f, 30.3f, 0.78f, 0.12f, 0.37f, kThatch);
    }
    Box(17.2f, YARD_Y + 0.34f, 34.9f, 1.7f, 0.15f, 1.32f, kWood);
    DrawLamp(16.7f, YARD_Y + 0.49f, 34.6f);
    Box(14.6f, YARD_Y, 40.2f, 3.1f, 0.055f, 4.3f, kWoodCut);
    Box(27.8f, YARD_Y, 34.0f, 3.7f, 2.12f, 4.7f, kWattle);
    PlinthRing(27.8f, 34.0f, 3.7f, 4.7f, 0.0f, 0.0f);
    CornerPosts(27.8f, 34.0f, 3.7f, 4.7f, 2.12f);
    Roof(27.8f, YARD_Y + 2.12f, 34.0f, 4.1f, 5.2f, 0.8f, kThatch);
    DrawCylinder((Vector3){25.5f, YARD_Y, 41.5f}, 0.94f, 1.03f, 0.83f, 12, PhaseColor(kStone));
    DrawCylinder((Vector3){25.5f, YARD_Y + 0.83f, 41.5f}, 0.67f, 0.67f, 0.01f, 12, PhaseColor((Color){52, 60, 50, 255}));
}

static void DrawWorkshop(void)
{
    HallShell(&kWorkshop, false);
    if (s_openHall != &kWorkshop) Roof(-7.0f, YARD_Y + 2.35f, -33.8f, 12.5f, 3.7f, 0.42f, kTile);
    for (int i = 0; i < 4; ++i) {
        const float x = -12.4f + 3.6f * i;
        Post((Vector3){x, YARD_Y, -32.4f}, (Vector3){x, YARD_Y + 2.42f, -32.4f}, 0.10f, 0.10f, kWood);
    }
    Box(-4.0f, YARD_Y, -39.0f, 2.47f, 0.64f, 1.25f, kWood);
    Box(-4.0f, YARD_Y + 0.64f, -39.0f, 2.72f, 0.13f, 1.40f, kWoodCut);
    Box(-10.0f, YARD_Y, -39.0f, 2.15f, 0.69f, 1.12f, kWood);
    Box(-10.0f, YARD_Y + 0.69f, -39.0f, 2.37f, 0.12f, 1.27f, kWoodCut);
    DrawLamp(-9.17f, YARD_Y + 0.81f, -39.42f);
    Box(-9.65f, YARD_Y + 0.22f, -42.2f, 2.7f, 0.38f, 1.11f, kWood);
    Box(-9.65f, YARD_Y + 0.60f, -42.2f, 2.66f, 0.081f, 1.05f, kWattle);
    for (int i = 0; i < 6; ++i)
        Post((Vector3){-12.4f, YARD_Y + 0.13f * (i % 3), -33.0f + 0.23f * i},
             (Vector3){-10.4f, YARD_Y + 0.13f * (i % 3), -33.0f + 0.23f * i}, 0.10f, 0.10f, kWoodCut);
}

static void DrawCakeYard(void)
{
    Box(52.0f, YARD_Y - 0.015f, 20.0f, 13.0f, 0.09f, 10.8f, (Color){143, 94, 75, 255});
    const Color mortar = PhaseColor((Color){99, 79, 65, 255});
    const float brickY = YARD_Y + 0.080f;
    for (int i = 0; i <= 19; ++i) {
        const float z = 14.9f + i * 0.53f;
        DrawLine3D((Vector3){45.6f, brickY, z}, (Vector3){58.3f, brickY, z}, mortar);
        for (int j = 0; j < 16; ++j) {
            const float x = 45.8f + j * 0.77f + (i % 2) * 0.385f;
            DrawLine3D((Vector3){x, brickY, z}, (Vector3){x, brickY, z + 0.53f}, mortar);
        }
    }
    Box(57.0f, YARD_Y, 17.8f, 2.5f, 2.17f, 6.6f, kWattle);
    Roof(56.5f, YARD_Y + 2.17f, 17.8f, 6.9f, 8.1f, 1.15f, kThatch);
    for (int i = 0; i < 4; ++i) {
        const float x = 46.0f + 2.1f * i;
        Post((Vector3){x, YARD_Y, 23.6f}, (Vector3){x, YARD_Y + 2.25f, 23.6f}, 0.07f, 0.055f, kBamboo);
        Post((Vector3){x, YARD_Y, 16.3f}, (Vector3){x, YARD_Y + 2.25f, 16.3f}, 0.07f, 0.055f, kBamboo);
        Post((Vector3){x, YARD_Y + 2.25f, 23.6f}, (Vector3){x, YARD_Y + 2.25f, 16.3f}, 0.055f, 0.055f, kBamboo);
        DrawCylinder((Vector3){x - 0.4f, YARD_Y + 2.05f, 19.85f + 0.5f * (i % 2)}, 0.61f, 0.78f, 0.24f, 7, PhaseColor(kLeaf));
    }
    Box(53.0f, YARD_Y + 0.45f, 17.1f, 3.8f, 0.17f, 1.25f, kWoodCut);
    Post((Vector3){51.55f, YARD_Y, 17.1f}, (Vector3){51.55f, YARD_Y + 0.46f, 17.1f}, 0.12f, 0.12f, kWood);
    Post((Vector3){54.45f, YARD_Y, 17.1f}, (Vector3){54.45f, YARD_Y + 0.46f, 17.1f}, 0.12f, 0.12f, kWood);
    DrawCylinder((Vector3){51.5f, YARD_Y, 21.6f}, 0.42f, 0.53f, 0.46f, 10, PhaseColor(kStone));
    Post((Vector3){51.5f, YARD_Y + 0.28f, 21.6f}, (Vector3){51.76f, YARD_Y + 0.96f, 21.6f}, 0.095f, 0.058f, kWoodCut);
    for (int i = 0; i < 5; ++i)
        Post((Vector3){55.9f, YARD_Y + 0.12f * (i % 3), 22.2f + 0.24f * i},
             (Vector3){57.1f, YARD_Y + 0.12f * (i % 3), 22.2f + 0.24f * i}, 0.11f, 0.12f, kWoodCut);
}

static void DrawDinh(void)
{
    if (DrawArch(ARCH_DINH, (Vector3){17.0f, YARD_Y, -25.0f}, 0.0f, (Vector3){1, 1, 1})) {
        DrawArch(ARCH_DINH_ALTAR, (Vector3){17.0f, YARD_Y + 0.45f, -27.6f}, 0.0f, (Vector3){1, 1, 1});
    } else {
    Box(17.0f, YARD_Y, -25.0f, 13.7f, 0.45f, 9.5f, kStone);
    Box(17.0f, YARD_Y, -19.9f, 7.0f, 0.23f, 1.3f, kStone);
    Box(17.0f, YARD_Y + 0.45f, -29.2f, 11.8f, 2.9f, 0.22f, kWattle);
    for (int i = 0; i < 5; ++i) {
        const float x = 11.5f + 2.75f * i;
        Post((Vector3){x, YARD_Y + 0.45f, -21.0f}, (Vector3){x, YARD_Y + 3.6f, -21.0f}, 0.19f, 0.165f, kWood);
        Post((Vector3){x, YARD_Y + 0.45f, -28.8f}, (Vector3){x, YARD_Y + 3.6f, -28.8f}, 0.19f, 0.165f, kWood);
    }
    Roof(17.0f, YARD_Y + 3.6f, -25.0f, 15.4f, 12.0f, 2.05f, kTile);
    }
    DrawLamp(11.7f, YARD_Y + 0.46f, -20.8f);
    DrawLamp(22.2f, YARD_Y + 0.46f, -20.8f);
    Box(28.0f, YARD_Y, -24.6f, 4.4f, 1.95f, 5.2f, kWattle);
    Roof(28.0f, YARD_Y + 1.95f, -24.6f, 5.2f, 6.0f, 0.86f, kThatch);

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
    Roof(31.4f, YARD_Y + 2.8f, -2.3f, 5.6f, 5.0f, 0.58f, kWattle);
    Box(24.2f, YARD_Y, -12.3f, 1.7f, 0.38f, 1.12f, kWood);
    DrawCylinderEx((Vector3){23.9f, YARD_Y + 0.89f, -12.3f}, (Vector3){24.54f, YARD_Y + 0.89f, -12.3f},
                   0.59f, 0.58f, 14, PhaseColor(kTile));
    DrawCylinder((Vector3){22.6f, YARD_Y, -8.0f}, 0.36f, 0.45f, 1.48f, 10, PhaseColor(kThatch));
    DrawCylinder((Vector3){22.6f, YARD_Y + 0.86f, -8.0f}, 0.409f, 0.412f, 0.10f, 10, PhaseColor(kWood));
}

static void DrawBanyan(float x, float z, float scale)
{
    const Vector3 ground = Grounded(x, z);
    const Vector3 upper = Vector3Add(ground, (Vector3){0.26f, 6.8f * scale, 0.28f});
    Post(ground, upper, 1.02f * scale, 0.43f * scale, kBark);
    for (int i = 0; i < 8; ++i) {
        const float angle = 0.785398f * i + 0.14f;
        const float radius = (3.4f + 1.28f * (float)(i % 3)) * scale;
        const float branchX = x + radius * cosf(angle);
        const float branchZ = z + radius * sinf(angle);
        const Vector3 branchGround = Grounded(branchX, branchZ);
        const Vector3 tip = {branchX, ground.y + (5.9f + 0.53f * (float)(i % 3)) * scale, branchZ};
        const Vector3 branchStart = Vector3Add(ground, (Vector3){0.0f, 3.7f * scale, 0.0f});
        Post(branchStart, tip, 0.33f * scale, 0.12f * scale, kBark);
        const float foot = (i % 3 == 0) ? 0.27f : 0.0f;
        const float hangingY = (i % 3 == 0) ? branchGround.y : tip.y - 2.3f * scale;
        Post((Vector3){branchX + 0.22f * scale, hangingY, branchZ}, tip, foot * scale, 0.076f * scale, kBark);
        const Color foliage = ColorLerp((Color){48, 80, 50, 255}, (Color){85, 119, 63, 255}, 0.22f * (float)(i % 4));
        DrawSphereEx(Vector3Add(tip, (Vector3){0.0f, 0.62f * scale, 0.0f}), 2.03f * scale, 6, 8, PhaseColor(foliage));
    }
    DrawSphereEx(Vector3Add(upper, (Vector3){0.0f, 0.67f * scale, 0.0f}), 3.74f * scale, 6, 9, PhaseColor(kLeaf));
}

static void DrawGuava(void)
{
    Vector3 ground = BaiDau_GetAnchor(BAI_DAU_GUAVA);
    ground.x -= 1.14f;
    ground.y = GetGroundHeightLamKinhMap(ground.x, ground.z);
    const Color bark = {154, 145, 118, 255};
    const Vector3 fork = Vector3Add(ground, (Vector3){0.04f, 2.45f, -0.26f});
    Post(ground, fork, 0.51f, 0.32f, bark);
    for (int i = 0; i < 6; ++i) {
        const float angle = i * 1.047198f;
        const Vector3 tip = Vector3Add(fork, (Vector3){3.12f * cosf(angle), 0.65f + 0.55f * (float)(i % 2), 2.87f * sinf(angle)});
        Post(fork, tip, 0.24f, 0.055f, bark);
        DrawSphereEx(Vector3Add(tip, (Vector3){0.0f, 0.62f, 0.0f}), 1.57f, 5, 8,
                     PhaseColor(ColorLerp(kLeaf, (Color){114, 142, 77, 255}, 0.26f * (float)(i % 3))));
        DrawSphereEx(Vector3Add(tip, (Vector3){0.18f, -0.12f, 0.18f}), 0.095f, 4, 6, PhaseColor((Color){171, 172, 81, 255}));
    }
}

static void DrawRiver(void)
{
    // Keep the surface opaque in the map pass and let the terrain establish the bank.
    const float zMin = GRID_MIN_Z;
    const float zMax = GRID_MIN_Z + (GRID_ROWS - 1) * GRID_STEP;
    for (float z = zMin; z < zMax; z += GRID_STEP) {
        const float next = z + GRID_STEP;
        const float bank0 = RiverBank(z) + 2.0f;
        const float bank1 = RiverBank(next) + 2.0f;
        for (int i = 0; i < 6; ++i) {
            const float a = (float)i / 6.0f;
            const float b = (float)(i + 1) / 6.0f;
            const Vector3 al = {Lerp(GRID_MIN_X, bank0, a), WATER_Y, z};
            const Vector3 ar = {Lerp(GRID_MIN_X, bank0, b), WATER_Y, z};
            const Vector3 bl = {Lerp(GRID_MIN_X, bank1, a), WATER_Y, next};
            const Vector3 br = {Lerp(GRID_MIN_X, bank1, b), WATER_Y, next};
            const float flow = 0.18f + 0.12f * cosf(z * 0.22f + i * 1.88f - s_time * 0.59f);
            const Color deep = (s_phase >= 5) ? (Color){48, 77, 87, 255} : (Color){69, 111, 121, 255};
            const Color lit = (s_phase >= 5) ? (Color){70, 99, 109, 255} : (Color){126, 164, 171, 255};
            Color water = ColorLerp(deep, lit, flow + 0.42f * (1.0f - a));
            water = ColorLerp(water, kLighting[s_phase].sky, s_phase == 4 ? 0.24f : 0.13f);
            DrawTriangle3D(al, bl, ar, water);
            DrawTriangle3D(ar, bl, br, water);
        }
    }
    const Color current = s_phase >= 5 ? (Color){80, 104, 106, 255} : (Color){136, 166, 164, 255};
    for (int i = 0; i < 54; ++i) {
        const float z = zMin + fmodf((float)i * 18.3f + s_time * (0.47f + 0.06f * (float)(i % 4)), zMax - zMin - 6.0f);
        const float x = RiverBank(z) - 2.7f - 4.4f * (float)(i % 11);
        const float length = 1.1f + 0.57f * (float)(i % 7);
        const Vector3 a = {x, WATER_Y + 0.013f, z};
        const Vector3 b = {x - 0.46f, WATER_Y + 0.013f, z + length};
        const Vector3 c = {x + 0.20f, WATER_Y + 0.013f, z + 0.67f * length};
        DrawTriangle3D(a, b, c, current);
    }
    const Vector3 stone = BaiDau_GetAnchor(BAI_DAU_OFFERING_STONE);
    Boulder(stone, 0.89f, kStone);
    DrawBanyan(-60.6f, -35.3f, 0.72f);
}

static void DrawRegionalWater(void)
{
    const Color color = (s_phase >= 5) ? (Color){49, 80, 92, 255} : (Color){87, 133, 145, 255};
    for (size_t i = 0; i + 1 < sizeof(kRegionalRiver) / sizeof(kRegionalRiver[0]); ++i) {
        const Vector2 p = kRegionalRiver[i];
        const Vector2 q = kRegionalRiver[i + 1];
        const Vector2 delta = Vector2Normalize(Vector2Subtract(q, p));
        const Vector2 n = Vector2Scale((Vector2){-delta.y, delta.x}, 114.0f);
        const Vector3 a = {p.x + n.x, REGIONAL_WATER_Y, p.y + n.y};
        const Vector3 b = {q.x + n.x, REGIONAL_WATER_Y, q.y + n.y};
        const Vector3 c = {p.x - n.x, REGIONAL_WATER_Y, p.y - n.y};
        const Vector3 d = {q.x - n.x, REGIONAL_WATER_Y, q.y - n.y};
        DrawTriangle3D(a, b, c, color);
        DrawTriangle3D(b, d, c, color);
    }
}

static void DrawApproach(void)
{
    const Color road = PhaseColor((Color){156, 120, 86, 255});
    const Vector2 focus = {s_focus.x, s_focus.z};
    for (size_t i = 0; i < sizeof(kApproach) / sizeof(kApproach[0]); ++i) {
        const Path *path = &kApproach[i];
        if (PointSegmentDistance(focus, path->a, path->b) > 590.0f) continue;
        const Vector2 forward = Vector2Subtract(path->b, path->a);
        const int count = (int)ceilf(Vector2Length(forward) / 3.5f);
        const Vector2 side = Vector2Scale(Vector2Normalize((Vector2){forward.y, -forward.x}), path->halfWidth);
        for (int j = 0; j < count; ++j) {
            const Vector2 a = Vector2Add(path->a, Vector2Scale(forward, (float)j / count));
            const Vector2 b = Vector2Add(path->a, Vector2Scale(forward, (float)(j + 1) / count));
            if (Vector2DistanceSqr(a, focus) > 610.0f * 610.0f) continue;
            Vector3 al = Grounded(a.x + side.x, a.y + side.y);
            Vector3 ar = Grounded(a.x - side.x, a.y - side.y);
            Vector3 bl = Grounded(b.x + side.x, b.y + side.y);
            Vector3 br = Grounded(b.x - side.x, b.y - side.y);
            al.y += 0.061f;
            ar.y += 0.061f;
            bl.y += 0.061f;
            br.y += 0.061f;
            DrawTriangle3D(al, ar, bl, road);
            DrawTriangle3D(ar, br, bl, road);
        }
    }
    const Vector3 entrance = BaiDau_GetLamKinhEntrance();
    if (Vector3DistanceSqr(entrance, s_focus) < 580.0f * 580.0f) {
        const Vector3 left = Grounded(entrance.x, entrance.z - 4.0f);
        const Vector3 right = Grounded(entrance.x, entrance.z + 4.0f);
        Post(left, Vector3Add(left, (Vector3){0, 3.25f, 0}), 0.24f, 0.22f, kWood);
        Post(right, Vector3Add(right, (Vector3){0, 3.25f, 0}), 0.24f, 0.22f, kWood);
        Post(Vector3Add(left, (Vector3){0, 3.20f, 0}), Vector3Add(right, (Vector3){0, 3.20f, 0}),
             0.17f, 0.17f, kWood);
    }
}

static void DrawRiceFields(void)
{
    const Color ridge = {128, 110, 74, 255};
    for (int i = 0; i < 6; ++i) {
        const float z = -54.0f + 22.2f * (float)i;
        for (int j = 0; j < 8; ++j) {
            const Vector3 dike = Grounded(76.0f + 5.7f * j, z);
            Box(dike.x, dike.y - 0.03f, dike.z, 5.75f, 0.16f, 0.66f, ridge);
        }
    }
}

static void DrawMountainSilhouette(void)
{
    static const float profile[] = {14, 25, 33, 49, 47, 64, 63, 69, 57, 40, 46, 29, 22, 17};
    const Color base = ColorLerp(kLighting[s_phase].sky, (Color){63, 87, 90, 255}, 0.71f);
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
    const Color eye = ColorLerp(base, kLighting[s_phase].sky, s_phase == 6 ? 0.18f : 0.38f);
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
    const float radius = fmaxf(0.0f, agentRadius);
    const float step = fmaxf(0.0f, stepHeight);
    BaiDau_ClampPlayer(pos);
    for (int i = 0; i < s_solidCount; ++i) {
        const Solid *solid = &s_solids[i];
        if (pos->y >= solid->top - 0.025f) continue;
        const float dx = pos->x - solid->x;
        const float dz = pos->z - solid->z;
        if (solid->round) {
            const float limit = solid->rx + radius;
            const float distance = sqrtf(dx * dx + dz * dz);
            if (distance >= limit) continue;
            if (distance > 0.0001f) {
                pos->x = solid->x + limit * dx / distance;
                pos->z = solid->z + limit * dz / distance;
            } else pos->x = solid->x + limit;
        } else {
            const float overlapX = solid->rx + radius - fabsf(dx);
            const float overlapZ = solid->rz + radius - fabsf(dz);
            if (overlapX <= 0.0f || overlapZ <= 0.0f) continue;
            if (inOutGroundY && solid->top - GetGroundHeightLamKinhMap(pos->x, pos->z) <= step) {
                *inOutGroundY = fmaxf(*inOutGroundY, solid->top);
                continue;
            }
            if (overlapX < overlapZ) pos->x += (dx >= 0.0f) ? overlapX : -overlapX;
            else pos->z += (dz >= 0.0f) ? overlapZ : -overlapZ;
        }
    }
    if (inOutGroundY) *inOutGroundY = fmaxf(*inOutGroundY, GetGroundHeightLamKinhMap(pos->x, pos->z));
}

void BaiDau_SetStoryLighting(int phase)
{
    const int count = (int)(sizeof(kLighting) / sizeof(kLighting[0]));
    if (phase < 0 || phase >= count) return;
    s_phase = phase;
    const BaiDauLighting *lighting = &kLighting[phase];
    Environment_SetAmbientColor(lighting->ambient);
    Environment_SetSunColor(lighting->sun);
    Environment_SetSunDirection(lighting->sunDirection);
    Environment_SetSunIntensity(lighting->direct);
    Environment_SetShadowColor((Color){21, 27, 33, 122});
    Environment_SetFogConfig((EnvFogConfig){
        .color = lighting->sky,
        .start = lighting->fogNear,
        .end = lighting->fogFar,
        .density = (phase == 6) ? 0.64f : 0.36f,
        .enabled = true,
    });
}

Color BaiDau_GetSkyColor(void)
{
    return kLighting[s_phase].sky;
}

static bool InsideHall(const Hall *hall, Vector3 pos)
{
    return fabsf(pos.x - hall->x) < hall->width * 0.5f &&
           fabsf(pos.z - hall->z) < hall->depth * 0.5f;
}

void BaiDau_SetInteriorFocus(Vector3 playerPosition)
{
    s_focus = playerPosition;
    s_openHall = NULL;
    if (InsideHall(&kHome, playerPosition)) s_openHall = &kHome;
    else if (InsideHall(&kWorkshop, playerPosition)) s_openHall = &kWorkshop;
}

void LamKinh_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

void InitLamKinhMap(void)
{
    // Same-scale map activation can call Init again with the old resources still live.
    UnloadLamKinhMap();
    if (!CreateRegion()) {
        UnloadRegion();
        TraceLog(LOG_WARNING, "LAM_KINH: regional elevation unavailable; using Bãi Dâu terrain only");
    }
    LoadArchModels();
    LoadVillageTextures();
    s_terrain = CreateTerrain();
    s_ready = s_terrain.meshCount > 0;
    s_time = 0.0f;
    s_solidCount = 0;
    s_openHall = NULL;
    s_cameraValid = false;
    s_focus = BaiDau_GetAnchor(BAI_DAU_CAKE);
    if (s_ready) {
        s_terrainGrain = CreateTerrainGrain();
        if (s_terrainGrain.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
        Image image = GenImageGradientRadial(64, 64, 0.04f, WHITE, (Color){255, 255, 255, 0});
        if (image.data) {
            s_hazePuff = LoadTextureFromImage(image);
            UnloadImage(image);
            if (s_hazePuff.id != 0) SetTextureFilter(s_hazePuff, TEXTURE_FILTER_BILINEAR);
        }
        CreateForest();
        CreateVillageFlora();
        CreateRice();
        CreateVillageStone();
        CreateVillageDebris();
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
    BaiDau_SetStoryLighting(1);
}

void UpdateLamKinhMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapProp_ResetNatureRenderStats();
    if (fabsf(s_focus.x) > 255.0f || fabsf(s_focus.z) > 235.0f) return;
    MapProp_UpdateFloraSystem(&s_flora, s_focus, dt);
    if (s_rice.ready) MapProp_PrepareMeadow(&s_rice, (Vector3){0});
}

void DrawLamKinhMap(void)
{
    if (!s_ready) return;
    const Vector3 origin = {0};
    const Color tint = kLighting[s_phase].propTint;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    for (int i = 0; i < s_region.tileCount; ++i) {
        const RegionTile *tile = &s_region.tiles[i];
        const float dx = eye.x - Clamp(eye.x, tile->minX, tile->maxX);
        const float dz = eye.z - Clamp(eye.z, tile->minZ, tile->maxZ);
        if (dx * dx + dz * dz < 7800.0f * 7800.0f) DrawModel(tile->model, origin, 1.0f, tint);
    }
    DrawModel(s_terrain, origin, 1.0f, tint);
    if (s_region.heights) {
        DrawRegionalWater();
        DrawApproach();
    } else DrawMountainSilhouette();
    if (fabsf(eye.x) <= 530.0f && fabsf(eye.z) <= 485.0f) {
        DrawRiver();
        DrawRiceFields();
        DrawDinh();
        DrawBanyan(2.0f, -18.8f, 1.0f);
        DrawCakeYard();
        DrawHouse();
        DrawWorkshop();
        DrawGuava();
    }
    if (fabsf(eye.x) <= 280.0f && fabsf(eye.z) <= 260.0f) {
        MapProp_DrawRockSystem(&s_villageRocks, false);
        MapProp_DrawDebrisSystem(&s_groundDebris, eye);
        MapProp_DrawFloraSystem(&s_flora);
        if (s_rice.ready) MapProp_DrawMeadow(&s_rice, origin, s_time, s_flora.windDirection, 0.078f);
    }
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.77f, 0.41f}, 0.22f);
}

void DrawTransparentLamKinhMap(void)
{
    if (s_phase != 6 || !s_cameraValid || s_hazePuff.id == 0 || Vector3LengthSqr(s_focus) > 156.0f * 156.0f) return;
    static const Vector2 locations[] = {
        {-65.0f, -42.0f}, {-59.0f, -26.0f}, {-53.0f, -15.0f}, {-66.0f, 5.0f},
        {-43.0f, -32.0f}, {-39.0f, -22.0f}, {-27.0f, -26.0f}, {-13.0f, -17.0f},
    };
    const Rectangle source = {0, 0, (float)s_hazePuff.width, (float)s_hazePuff.height};
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    for (size_t i = 0; i < sizeof(locations) / sizeof(locations[0]); ++i) {
        const float drift = sinf(s_time * 0.15f + (float)i * 1.16f);
        Vector3 p = Grounded(locations[i].x + 2.2f * drift, locations[i].y);
        p.y = fmaxf(p.y, WATER_Y) + 0.56f + 0.26f * drift;
        DrawBillboardRec(s_camera, s_hazePuff, source, p, (Vector2){26.0f + 4.0f * drift, 2.5f},
                         (Color){178, 190, 193, (unsigned char)(38 - 2 * i)});
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

void UnloadLamKinhMap(void)
{
    if (s_ready) UnloadModel(s_terrain);
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    MapProp_UnloadFloraSystem(&s_flora);
    MapProp_UnloadMeadow(&s_rice);
    MapProp_UnloadRockSystem(&s_villageRocks);
    MapProp_UnloadDebrisSystem(&s_groundDebris);
    MapProp_UnloadTreeSystem(&s_forest);
    s_forest = (MapTreeSystem){0};
    UnloadRegion();
    if (s_hazePuff.id != 0) UnloadTexture(s_hazePuff);
    s_hazePuff = (Texture2D){0};
    s_terrain = (Model){0};
    s_ready = false;
    s_solidCount = 0;
    s_openHall = NULL;
    s_cameraValid = false;
}

