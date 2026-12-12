#include "maps/worlds/bai_dau/bai_dau.h"

#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "environment/volumetric/volumetric_fog.h"
#include "maps/toolkit/map_shadow.h"
#include "core/resource_manager.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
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
    float fogDensity;
    float fogCoverage;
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
    BoundingBox bounds;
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
    {{155, 178, 181, 255}, {208, 214, 208, 255}, {154, 169, 188, 255}, {255, 217, 168, 255}, {0.80f, -0.31f, -0.52f}, 0.85f, 55.0f, 185.0f, 0.008f, 0.48f},
    {{170, 195, 205, 255}, {250, 244, 218, 255}, {169, 181, 191, 255}, {255, 238, 200, 255}, {0.60f, -0.65f, -0.37f}, 1.0f, 75.0f, 215.0f, 0.0052f, 0.39f},
    {{173, 204, 219, 255}, {255, 255, 245, 255}, {166, 183, 190, 255}, {255, 251, 229, 255}, {0.17f, -0.98f, -0.10f}, 1.1f, 90.0f, 250.0f, 0.0042f, 0.33f},
    {{159, 189, 198, 255}, {252, 238, 207, 255}, {155, 172, 178, 255}, {255, 225, 175, 255}, {-0.52f, -0.70f, 0.30f}, 1.0f, 75.0f, 220.0f, 0.0055f, 0.42f},
    {{154, 123, 118, 255}, {238, 185, 149, 255}, {161, 155, 166, 255}, {255, 170, 109, 255}, {-0.80f, -0.27f, 0.49f}, 0.80f, 55.0f, 190.0f, 0.013f, 0.51f},
    {{44, 56, 72, 255}, {117, 139, 164, 255}, {109, 122, 146, 255}, {133, 163, 205, 255}, {-0.32f, -0.61f, 0.70f}, 0.37f, 46.0f, 170.0f, 0.018f, 0.50f},
    {{34, 45, 54, 255}, {102, 122, 141, 255}, {96, 110, 131, 255}, {115, 133, 150, 255}, {-0.32f, -0.61f, 0.70f}, 0.24f, 38.0f, 145.0f, 0.026f, 0.58f},
};

// Phase order matches kLighting/story time: dawn, morning, noon, afternoon,
// dusk, night, midnight. Bloom follows the key, with a quieter
// midnight profile so pale mist does not overwhelm the distant silhouettes.
static const PostFXMapProfile kPostProfiles[7] = {
    {.enabled = true, .exposure = 1.04f, .contrast = 1.04f, .saturation = 0.98f,
     .bloomIntensity = 0.22f, .bloomThreshold = 1.13f, .bloomKnee = 0.38f, .bloomScatter = 0.60f,
     .hueRestore = 0.20f, .highlightProtection = 0.45f, .gtaoStrength = 0.50f,
     .shadowTint = {0.94f, 0.97f, 1.06f}, .highlightTint = {1.07f, 1.00f, 0.88f}, .gtaoTint = {0.74f, 0.74f, 0.62f}},
    {.enabled = true, .exposure = 1.00f, .contrast = 1.04f, .saturation = 0.99f,
     .bloomIntensity = 0.16f, .bloomThreshold = 1.25f, .bloomKnee = 0.34f, .bloomScatter = 0.56f,
     .hueRestore = 0.17f, .highlightProtection = 0.55f, .gtaoStrength = 0.50f,
     .shadowTint = {0.93f, 0.98f, 1.05f}, .highlightTint = {1.05f, 1.01f, 0.92f}, .gtaoTint = {0.72f, 0.75f, 0.62f}},
    {.enabled = true, .exposure = 0.98f, .contrast = 1.04f, .saturation = 0.98f,
     .bloomIntensity = 0.13f, .bloomThreshold = 1.35f, .bloomKnee = 0.32f, .bloomScatter = 0.48f,
     .hueRestore = 0.15f, .highlightProtection = 0.63f, .gtaoStrength = 0.46f,
     .shadowTint = {0.94f, 0.99f, 1.04f}, .highlightTint = {1.03f, 1.01f, 0.95f}, .gtaoTint = {0.74f, 0.76f, 0.66f}},
    {.enabled = true, .exposure = 1.02f, .contrast = 1.05f, .saturation = 0.99f,
     .bloomIntensity = 0.19f, .bloomThreshold = 1.23f, .bloomKnee = 0.36f, .bloomScatter = 0.57f,
     .hueRestore = 0.19f, .highlightProtection = 0.53f, .gtaoStrength = 0.50f,
     .shadowTint = {0.92f, 0.97f, 1.06f}, .highlightTint = {1.06f, 1.01f, 0.90f}, .gtaoTint = {0.73f, 0.74f, 0.61f}},
    {.enabled = true, .exposure = 1.07f, .contrast = 1.03f, .saturation = 0.97f,
     .bloomIntensity = 0.26f, .bloomThreshold = 1.05f, .bloomKnee = 0.41f, .bloomScatter = 0.63f,
     .hueRestore = 0.25f, .highlightProtection = 0.46f, .gtaoStrength = 0.48f,
     .shadowTint = {0.88f, 0.94f, 1.08f}, .highlightTint = {1.09f, 0.99f, 0.84f}, .gtaoTint = {0.68f, 0.66f, 0.58f}},
    {.enabled = true, .exposure = 1.15f, .contrast = 1.02f, .saturation = 0.94f,
     .bloomIntensity = 0.32f, .bloomThreshold = 0.90f, .bloomKnee = 0.46f, .bloomScatter = 0.65f,
     .hueRestore = 0.30f, .highlightProtection = 0.27f, .gtaoStrength = 0.44f,
     .shadowTint = {0.84f, 0.92f, 1.12f}, .highlightTint = {1.08f, 0.99f, 0.85f}, .gtaoTint = {0.58f, 0.66f, 0.84f}},
    {.enabled = true, .exposure = 1.18f, .contrast = 1.01f, .saturation = 0.89f,
     .bloomIntensity = 0.21f, .bloomThreshold = 0.87f, .bloomKnee = 0.43f, .bloomScatter = 0.60f,
     .hueRestore = 0.22f, .highlightProtection = 0.22f, .gtaoStrength = 0.44f,
     .shadowTint = {0.82f, 0.90f, 1.14f}, .highlightTint = {1.07f, 0.98f, 0.86f}, .gtaoTint = {0.55f, 0.63f, 0.85f}},
};
static const float kGodRayByPhase[7] = {0.90f, 0.60f, 0.35f, 0.55f, 0.95f, 0.16f, 0.0f};
static const float kCloudStrengthByPhase[7] = {0.34f, 0.38f, 0.42f, 0.38f, 0.30f, 0.0f, 0.0f};
static const float kMistDensityByPhase[7] = {1.30f, 0.80f, 0.45f, 0.70f, 1.15f, 1.50f, 1.80f};

static const Color kWood = {93, 65, 49, 255};
static const Color kWoodCut = {141, 106, 72, 255};
static const Color kWattle = {153, 126, 86, 255};
static const Color kTile = {125, 65, 46, 255};
static const Color kThatch = {118, 115, 71, 255};
static const Color kStone = {107, 111, 97, 255};
static const Color kBamboo = {108, 128, 63, 255};
static const Color kLantern = {225, 153, 74, 255};

static Model s_terrain;
static Model s_villageRiver;
static Model s_approachModel;
static MapMeadowSurface s_approachGrass;
static Texture2D s_terrainGrain;
static RegionTerrain s_region;
static MapTreeSystem s_forest;
static MapSkyDome s_sky;
static Model s_regionalRiver;
static LocalFogVolume s_mistBase[8];
static int s_mistIds[8];
static int s_mistCount;
static bool s_ready;
static int s_phase = 1;
typedef struct {
    BaiDauLighting light;
    PostFXMapProfile post;
    float night, moonOcclusion, godRay, cloud, mist;
} VillageLook;

static VillageLook s_look, s_lookFrom;
static float s_lookProgress;
static bool s_storyLightingSet;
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
    return ColorTint(color, s_look.light.propTint);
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
    VillageSoil soil = {0};
    for (size_t i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); ++i) {
        const Path *path = &kPaths[i];
        const float distance = PointSegmentDistance(point, path->a, path->b);
        soil.road = fmaxf(soil.road, 1.0f - Smooth(path->halfWidth - 0.7f, path->halfWidth + 1.2f, distance));
        const float rut = fabsf(distance - 0.30f * path->halfWidth);
        soil.track = fmaxf(soil.track, 1.0f - Smooth(0.20f, 0.70f, rut));
    }
    const float yard = (1.0f - Smooth(8.0f, 15.0f, fabsf(x - 15.0f))) *
                       (1.0f - Smooth(5.0f, 15.0f, fabsf(z + 11.0f)));
    soil.road = fmaxf(soil.road, yard * 0.76f);
    soil.track *= 1.0f - yard * 0.9f;
    soil.stream = VillageStreamMask(x, z);
    soil.bank = 1.0f - Smooth(0.2f, 9.2f, x - RiverBank(z));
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
    const float edge = fminf(x - 76.0f, 116.5f - x);
    const float rice = Smooth(-1.4f, 0.8f, edge) * Smooth(-55.0f, -53.0f, z) *
                       (1.0f - Smooth(78.0f, 80.0f, z)) * (1.0f - soil.road);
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
    { 169.0f, -158.0f, 78.0f, 94.0f, 0.75f},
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
    const float upland = Smooth(34.0f, 125.0f, y);
    const float scree = fmaxf(Smooth(170.0f, 390.0f, y), (1.0f - Smooth(0.63f, 0.81f, normal.y)) * 0.72f);
    Color color = ColorLerp((Color){78, 100, 69, 255}, (Color){116, 129, 81, 255}, grain);
    color = ColorLerp(color, ColorLerp((Color){47, 82, 62, 255}, (Color){76, 102, 73, 255}, grain), upland * 0.78f);
    color = ColorLerp(color, ColorLerp((Color){99, 101, 91, 255}, (Color){142, 132, 106, 255}, grain), scree * 0.68f);
    const float canopy = ValleyWoodland(x, z) * Smooth(-0.9f, 2.4f, y) * Smooth(0.65f, 0.88f, normal.y);
    const Color forestFloor = ColorLerp((Color){49, 74, 49, 255}, (Color){79, 98, 61, 255}, grain);
    color = ColorLerp(color, forestFloor, canopy * 0.74f);
    color = ColorLerp(color, (Color){138, 127, 98, 255}, 0.46f * (1.0f - Smooth(-21.0f, -1.0f, y)));
    return color;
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
            const float y = BlendedHeight(x, z);
            const float blend = DemWeight(x, z);
            const VillageSoil soil = blend < 1.0f ? SampleVillageSoil(x, z) : (VillageSoil){0};
            Vector3 distantNormal = {0, 1, 0};
            if (blend > 0.0f) {
                // A wider gradient keeps regional slope tones stable along shared tile edges.
                const float dx = BlendedHeight(x + 12.0f, z) - BlendedHeight(x - 12.0f, z);
                const float dz = BlendedHeight(x, z + 12.0f) - BlendedHeight(x, z - 12.0f);
                distantNormal = Vector3Normalize((Vector3){-dx, 24.0f, -dz});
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

// One continuous 14–15 cm/texel field. RGB stores road wear, wheel ruts
// and dry stream. Alpha holds repeatable grass detail, sampled independently.
// Rasterize only the influence rectangle of each path at initialization.
// Stamp the actual accepted roots into terrain blue. The terrain shader
// samples this field in world coordinates, independently of blade LOD.
static void StampVillageGrass(Color *pixels, int width, int height,
                              const MapMeadowPlacement *grass, int count)
{
    const float dx = (GRID_MAX_X - GRID_MIN_X) / width;
    const float dz = (GRID_MAX_Z - GRID_MIN_Z) / height;
    for (int i = 0; i < count; ++i) {
        const float u = (grass[i].position.x - GRID_MIN_X) / dx - 0.5f;
        const float v = (grass[i].position.z - GRID_MIN_Z) / dz - 0.5f;
        const float reach = 1.72f * grass[i].radius;
        const float invR2 = 1.0f / (reach * reach);
        const int x0 = (int)fmaxf(0.0f, ceilf(u - reach / dx));
        const int z0 = (int)fmaxf(0.0f, ceilf(v - reach / dz));
        const int x1 = (int)fminf(width - 1, floorf(u + reach / dx));
        const int z1 = (int)fminf(height - 1, floorf(v + reach / dz));
        for (int r = z0; r <= z1; ++r) {
            for (int c = x0; c <= x1; ++c) {
                const float x = (c - u) * dx, z = (r - v) * dz;
                const float falloff = fmaxf(0.0f, 1.0f - (x*x + z*z) * invR2);
                Color *pixel = &pixels[r * width + c];
                pixel->b += (unsigned char)((255 - pixel->b) * falloff * falloff * 0.76f);
            }
        }
    }
}

static Texture2D CreateTerrainGrain(const MapMeadowPlacement *grass, int count)
{
    enum { W = 2048, H = 1536 };
    const float dx = (GRID_MAX_X - GRID_MIN_X) / W;
    const float dz = (GRID_MAX_Z - GRID_MIN_Z) / H;
    // Reuse the RGBA image in place. Only the green channel supplies detail.
    Image field = LoadImage("assets/textures/grass_ground_diffuse.png");
    if (field.data) {
        ImageResize(&field, W, H);
        ImageFormat(&field, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    }
    if (!field.data || field.width != W || field.height != H ||
        field.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        if (field.data) UnloadImage(field);
        field = GenImageColor(W, H, BLACK);
    }
    Color *pixels = field.data;
    if (!pixels) return (Texture2D){0};
    double sum = 0.0;
    for (int i = 0; i < W * H; ++i) sum += pixels[i].g;
    const float mean = (float)(sum / (W * H));
    float yardX[W];
    for (int c = 0; c < W; ++c) {
        const float x = GRID_MIN_X + (c + 0.5f) * dx;
        yardX[c] = 1.0f - Smooth(8.0f, 15.0f, fabsf(x - 15.0f));
    }
    for (int r = 0; r < H; ++r) {
        const float z = GRID_MIN_Z + (r + 0.5f) * dz;
        const float yardZ = 1.0f - Smooth(5.0f, 15.0f, fabsf(z + 11.0f));
        for (int c = 0; c < W; ++c) {
            const int i = r * W + c;
            const float grain = Clamp(195.0f + 1.75f * (pixels[i].g - mean), 98.0f, 255.0f);
            pixels[i] = (Color){(unsigned char)(194 * yardX[c] * yardZ), 0,
                                0, (unsigned char)grain};
        }
    }
    for (size_t k = 0; k < sizeof(kPaths) / sizeof(kPaths[0]); ++k) {
        const Path path = kPaths[k];
        const float margin = path.halfWidth + 1.3f;
        const int x0 = (int)fmaxf(0, (fminf(path.a.x, path.b.x) - margin - GRID_MIN_X) / dx);
        const int x1 = (int)fminf(W, (fmaxf(path.a.x, path.b.x) + margin - GRID_MIN_X) / dx + 1);
        const int z0 = (int)fmaxf(0, (fminf(path.a.y, path.b.y) - margin - GRID_MIN_Z) / dz);
        const int z1 = (int)fminf(H, (fmaxf(path.a.y, path.b.y) + margin - GRID_MIN_Z) / dz + 1);
        for (int r = z0; r < z1; ++r) {
            for (int c = x0; c < x1; ++c) {
                const Vector2 at = {GRID_MIN_X + (c + 0.5f) * dx, GRID_MIN_Z + (r + 0.5f) * dz};
                const float d = PointSegmentDistance(at, path.a, path.b);
                const float road = 1.0f - Smooth(path.halfWidth - 0.7f, path.halfWidth + 1.2f, d);
                const float rut = 1.0f - Smooth(0.13f, 0.55f, fabsf(d - 0.30f * path.halfWidth));
                Color *pixel = &pixels[r * W + c];
                pixel->r = (unsigned char)fmaxf(pixel->r, 255 * road);
                if (path.halfWidth >= 2.1f)
                    pixel->g = (unsigned char)fmaxf(pixel->g, 255 * rut);
            }
        }
    }
    StampVillageGrass(pixels, W, H, grass, count);
    Texture2D texture = LoadTextureFromImage(field);
    UnloadImage(field);
    if (texture.id) {
        GenTextureMipmaps(&texture);
        SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(texture, TEXTURE_WRAP_REPEAT);
    }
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
    const char *noDEM = getenv("WUXING_BAI_DAU_NO_DEM");
    if ((noDEM && strcmp(noDEM, "1") == 0) || !LoadRegionHeights()) return false;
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
                .bounds = GetMeshBoundingBox(model.meshes[0]),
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

static void AddForestTree(MapTreePlacement *trees, int *count, float x, float z,
                          uint32_t seed, bool authored, float woodland)
{
    if (*count >= REGION_TREE_LIMIT) return;
    Vector3 ground, normal;
    SampleGroundSurfaceLamKinhMap(x, z, &ground, &normal);
    if (ground.y < -6.5f || (authored && ground.y < WATER_Y) || normal.y < 0.70f ||
        OnApproach(x, z, 9.0f) || GetWaterInfoLamKinhMap(x, z, NULL, NULL)) return;

    const float variant = UnitHash(seed);
    const float layered = Clamp(woodland, 0.0f, 1.0f);
    const float scale = (0.67f + 0.48f * UnitHash(seed + 183u)) * (1.0f + 0.31f * layered);
    const float heightScale = 0.85f + 0.48f * UnitHash(seed + 61u);
    MapTreeArchetype type = (authored || woodland > 0.13f || (fabsf(x) < 235.0f && fabsf(z) < 180.0f))
        ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_MEADOW_OAK;
    if (ground.y > 55.0f && variant > 0.63f) type = MAP_TREE_ANCIENT_PINE;
    else if (!authored && variant < 0.18f) type = MAP_TREE_BAMBOO;
    else if (!authored && variant < 0.29f && ground.y < 7.0f && woodland > 0.15f)
        type = MAP_TREE_WEEPING_WILLOW;
    const Color sunlit = ColorLerp((Color){175, 198, 145, 255}, (Color){227, 241, 179, 255}, variant);
    const Color sheltered = ColorLerp((Color){145, 171, 121, 255}, (Color){203, 216, 154, 255}, variant);
    trees[(*count)++] = (MapTreePlacement){
        .position = ground,
        .scaleXZ = scale,
        .scaleY = scale * heightScale,
        .rotationDeg = variant * 360.0f,
        .phase = UnitHash(seed + 1723u),
        .canopyTint = ColorLerp(sunlit, sheltered, layered),
        .archetype = type,
    };
}

static bool InValleyWoodlandGrid(float x, float z)
{
    return x >= -395.0f && x < 325.0f && z >= -310.0f && z < 100.0f;
}

static void AddValleyWoodland(MapTreePlacement *trees, int *count)
{
    // One jittered candidate per cell avoids regular rows and overlapping
    // trunks. The woodland mask creates clearings within the same budget.
    const int begin = *count;
    const float spacing = 8.5f;
    for (int row = 0; row < 48; ++row) {
        for (int col = 0; col < 84; ++col) {
            const uint32_t seed = (uint32_t)(row * 487 + col * 13 + 32171);
            const float x = -395.0f + spacing * (col + 0.14f + 0.72f * UnitHash(seed + 11u));
            const float z = -310.0f + spacing * (row + 0.14f + 0.72f * UnitHash(seed + 147u));
            if (InsideVillageTerrain(x, z)) continue;
            const float woodland = ValleyWoodland(x, z);
            if (woodland < 0.13f || UnitHash(seed + 347u) > woodland * 0.91f) continue;
            AddForestTree(trees, count, x, z, seed, false, woodland);
        }
    }
    TraceLog(LOG_INFO, "LAM_KINH_WOODLAND: valley=%d", *count - begin);
}

static void CreateForest(void)
{
    MapTreePlacement *trees = MemAlloc(REGION_TREE_LIMIT * sizeof(MapTreePlacement));
    if (!trees) return;
    int count = 0;
    for (size_t i = 0; i < sizeof(kBroadleafPosition) / sizeof(kBroadleafPosition[0]); ++i)
        AddForestTree(trees, &count, kBroadleafPosition[i].x, kBroadleafPosition[i].y, (uint32_t)i + 77u, true, 0.0f);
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
        AddValleyWoodland(trees, &count);
        // Wider spacing beyond the glades and the village-facing slopes.
        for (int row = 0; row <= 74; ++row) {
            for (int col = 0; col <= 173; ++col) {
                const uint32_t seed = (uint32_t)(row * 191 + col + 3401);
                if (UnitHash(seed) < 0.29f) continue;
                const float x = -675.0f + 24.0f * col + 22.0f * (UnitHash(seed + 771u) - 0.5f);
                const float z = -1110.0f + 24.0f * row + 22.0f * (UnitHash(seed + 419u) - 0.5f);
                if (InsideVillageTerrain(x, z) || (InValleyWoodlandGrid(x, z) && ValleyWoodland(x, z) >= 0.13f) || (x > 2825.0f && x < 3100.0f && z > 130.0f && z < 400.0f)) continue;
                AddForestTree(trees, &count, x, z, seed, false, 0.0f);
            }
        }
        for (int r = 1; r < s_region.rows; r += 5) {
            for (int c = 1; c < s_region.cols; c += 5) {
                const uint32_t seed = (uint32_t)(r * s_region.cols + c + 13209);
                if (UnitHash(seed) < 0.31f) continue;
                const float x = s_region.minX + s_region.stepX * c + 77.0f * (UnitHash(seed + 112u) - 0.5f);
                const float z = s_region.minZ + s_region.stepZ * r + 77.0f * (UnitHash(seed + 592u) - 0.5f);
                if (x >= -750.0f && x <= 3500.0f && z >= -1160.0f && z <= 710.0f) continue;
                AddForestTree(trees, &count, x, z, seed, false, 0.0f);
            }
        }
    }
    s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 370.0f);
    TraceLog(LOG_INFO, "LAM_KINH_WOODLAND: total=%d", count);
    MemFree(trees);
}

typedef struct {
    Shader shader;
    int lightDir, strength, shadowMap, staticMap;
    int sunColor, skyAmbient, groundAmbient, upView;
    int cloud, worldFromView, debug, night, haze, lamp;
} VillageShader;

// DrawMesh iterates Raylib's twelve material slots.
enum { VILLAGE_MATERIAL_SLOTS = 12 };
static VillageShader s_villageMesh;
static VillageShader s_villageTerrain;
static VillageShader s_villageWater;
static VillageShader s_villageApproach;
static VillageShader s_villageRegion;
static int s_waterEye, s_waterSky, s_waterSun, s_waterToSun, s_waterTime;
static VillageShader s_villageBatch;
static Shader s_villageCaster;
static int s_villageDebug;
static int s_waterWake, s_waterWind;
static Vector4 s_wake;
static Vector3 s_lastFocus;
static bool s_villageReceivesShadow;

static VillageShader LoadVillageShader(const char *defines, bool batch)
{
    const Shader shader = ResourceManager_LoadShaderVariant("maps/toolkit/shaders/bai_dau_village.vs",
        "maps/toolkit/shaders/bai_dau_village.fs", defines);
    const int lightDir = GetShaderLocation(shader, "u_villageLightDir");
    if (lightDir < 0) return (VillageShader){0};
    const int cloud = GetShaderLocation(shader, "u_cloudNoise");
    if (!batch) {
        MapShadow_ConfigureShader(shader);
        shader.locs[SHADER_LOC_MAP_METALNESS] = cloud;
    }
    return (VillageShader){shader, lightDir, GetShaderLocation(shader, "u_villageShadowStrength"),
        GetShaderLocation(shader, "shadowMap"), GetShaderLocation(shader, "staticShadowMap"),
        GetShaderLocation(shader, "u_villageSunColor"), GetShaderLocation(shader, "u_villageSkyAmbient"),
        GetShaderLocation(shader, "u_villageGroundAmbient"), GetShaderLocation(shader, "u_villageUpView"), cloud,
        GetShaderLocation(shader, "u_worldFromView"), GetShaderLocation(shader, "u_villageDebug"),
        GetShaderLocation(shader, "u_villageNight"), GetShaderLocation(shader, "u_villageHaze"),
        GetShaderLocation(shader, "u_lamp")};
}

static void BeginVillageReceiver(VillageShader receiver, bool batch)
{
    if (receiver.shader.id == 0) return;
    BeginShaderMode(receiver.shader);
    MapShadow_UpdateShader(receiver.shader);
    Matrix transform = rlGetMatrixTransform();
    if (receiver.worldFromView >= 0)
        SetShaderValueMatrix(receiver.shader, receiver.worldFromView, MatrixInvert(transform));
    if (receiver.debug >= 0)
        SetShaderValue(receiver.shader, receiver.debug, &s_villageDebug, SHADER_UNIFORM_INT);
    if (receiver.night >= 0)
        SetShaderValue(receiver.shader, receiver.night, &s_look.night, SHADER_UNIFORM_FLOAT);
    if (receiver.haze >= 0) {
        const Color sky = s_look.light.sky;
        const Vector3 haze = {sky.r / 255.0f, sky.g / 255.0f, sky.b / 255.0f};
        SetShaderValue(receiver.shader, receiver.haze, &haze, SHADER_UNIFORM_VEC3);
    }
    Environment_BindCloudShadowShader(receiver.shader);
    transform.m12 = transform.m13 = transform.m14 = 0.0f;
    const Vector3 light = Vector3Normalize(Vector3Transform(Vector3Negate(s_look.light.sunDirection), transform));
    const float strength = s_look.light.direct;
    SetShaderValue(receiver.shader, receiver.lightDir, &light, SHADER_UNIFORM_VEC3);
    SetShaderValue(receiver.shader, receiver.strength, &strength, SHADER_UNIFORM_FLOAT);
    const Color sun = s_look.light.sun;
    const Vector3 sunColor = {sun.r / 255.0f, sun.g / 255.0f, sun.b / 255.0f};
    const Color skyAmbient = Environment_GetSkyAmbient();
    const Color groundAmbient = Environment_GetGroundAmbient();
    const Vector3 skyColor = {skyAmbient.r / 255.0f, skyAmbient.g / 255.0f, skyAmbient.b / 255.0f};
    const Vector3 groundColor = {groundAmbient.r / 255.0f, groundAmbient.g / 255.0f, groundAmbient.b / 255.0f};
    Vector3 upView = Vector3Transform((Vector3){0.0f, 1.0f, 0.0f}, transform);
    const float upLength = Vector3Length(upView);
    if (upLength > 0.0001f) upView = Vector3Scale(upView, 1.0f / upLength);
    if (receiver.sunColor >= 0) SetShaderValue(receiver.shader, receiver.sunColor, &sunColor, SHADER_UNIFORM_VEC3);
    if (receiver.skyAmbient >= 0) SetShaderValue(receiver.shader, receiver.skyAmbient, &skyColor, SHADER_UNIFORM_VEC3);
    if (receiver.groundAmbient >= 0) SetShaderValue(receiver.shader, receiver.groundAmbient, &groundColor, SHADER_UNIFORM_VEC3);
    if (receiver.upView >= 0) SetShaderValue(receiver.shader, receiver.upView, &upView, SHADER_UNIFORM_VEC3);
    if (batch) {
        const Texture2D dynamic = EnvShadow_GetShadowMap(), fixed = EnvShadow_GetStaticShadowMap();
        const Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        SetShaderValueTexture(receiver.shader, receiver.shadowMap, dynamic.id ? dynamic : fallback);
        SetShaderValueTexture(receiver.shader, receiver.staticMap, fixed.id ? fixed : fallback);
        const Texture2D noise = Environment_GetCloudShadowFrame().noiseTexture;
        if (receiver.cloud >= 0) SetShaderValueTexture(receiver.shader, receiver.cloud, noise.id ? noise : fallback);
    }
}

static void BindVillageMaps(Material *material)
{
    MapShadow_AttachMaterial(material);
    Texture2D noise = Environment_GetCloudShadowFrame().noiseTexture;
    if (noise.id) material->maps[MATERIAL_MAP_METALNESS].texture = noise;
}

static void DrawVillageMesh(Model model, Color tint, Shader shader)
{
    if (!shader.id) {
        DrawModel(model, (Vector3){0}, 1.0f, tint);
        return;
    }
    for (int i = 0; i < model.meshCount; ++i) {
        Material material = model.materials[model.meshMaterial[i]];
        MaterialMap maps[VILLAGE_MATERIAL_SLOTS];
        memcpy(maps, material.maps, sizeof(maps));
        material.maps = maps;
        material.shader = shader;
        maps[MATERIAL_MAP_DIFFUSE].color = tint;
        if (s_villageRegion.shader.id && shader.id == s_villageRegion.shader.id && s_terrainGrain.id)
            maps[MATERIAL_MAP_DIFFUSE].texture = s_terrainGrain;
        BindVillageMaps(&material);
        DrawMesh(model.meshes[i], material, model.transform);
    }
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
    for (int i = 0; i < ARCH_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/models/architecture/%s.glb", kArchNames[i]);
        s_arch[i] = FileExists(path) ? ResourceManager_LoadModel(path) : (Model){0};
    }
}

static bool DrawArch(ArchAsset id, Vector3 at, float heading, Vector3 scale)
{
    if (s_arch[id].meshCount == 0) return false;
    const Model model = s_arch[id];
    if (s_villageCaster.id || (s_villageReceivesShadow && s_villageMesh.shader.id)) {
        const Matrix local = MatrixMultiply(MatrixMultiply(MatrixScale(scale.x, scale.y, scale.z),
                             MatrixRotateY(heading * DEG2RAD)), MatrixTranslate(at.x, at.y, at.z));
        const Matrix transform = MatrixMultiply(model.transform, local);
        if (!s_villageCaster.id) BeginVillageReceiver(s_villageMesh, false);
        for (int i = 0; i < model.meshCount; ++i) {
            Material material = model.materials[model.meshMaterial[i]];
            MaterialMap maps[VILLAGE_MATERIAL_SLOTS];
            memcpy(maps, material.maps, sizeof(maps));
            material.maps = maps;
            material.shader = s_villageCaster.id ? s_villageCaster : s_villageMesh.shader;
            if (!s_villageCaster.id) {
                maps[MATERIAL_MAP_DIFFUSE].color = ColorTint(maps[MATERIAL_MAP_DIFFUSE].color, PhaseColor(WHITE));
                BindVillageMaps(&material);
            }
            DrawMesh(model.meshes[i], material, transform);
        }
        if (!s_villageCaster.id) BeginVillageReceiver(s_villageBatch, true);
    } else {
        DrawModelEx(model, at, (Vector3){0, 1, 0}, heading, scale, PhaseColor(WHITE));
    }
    return true;
}

// Seamless village textures (assets/textures/village/). UVs are in world meters so the
// pattern keeps its scale on every piece. A missing file keeps the flat colour.
typedef enum { TEX_WALL, TEX_THATCH, TEX_TILE, TEX_PLANK, TEX_MAT, TEX_EARTH, TEX_STONE, TEX_BAMBOO, TEX_COUNT } VillageTex;
static const char *const kTexPaths[TEX_COUNT] = {
    "assets/textures/village/wall_wattle.png", "assets/textures/village/roof_thatch.png",
    "assets/textures/village/roof_tile.png", "assets/textures/village/wood_plank.png",
    "assets/textures/village/woven_mat.png", "assets/textures/village/yard_earth.png",
    "assets/textures/village/foundation_stone.png", "assets/textures/village/split_bamboo.png",
};
static const float kTexMeters[TEX_COUNT] = {2.15f, 1.55f, 1.45f, 1.7f, 0.95f, 2.4f, 1.25f, 0.75f};
static Texture2D s_tex[TEX_COUNT];

static void LoadVillageTextures(void)
{
    for (int i = 0; i < TEX_COUNT; ++i) {
        s_tex[i] = FileExists(kTexPaths[i])
            ? ResourceManager_LoadTextureVariant(kTexPaths[i], true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT)
            : (Texture2D){0};
    }
}

static int TexForColor(Color c)
{
    if (ColorIsEqual(c, kWattle)) return TEX_WALL;
    if (ColorIsEqual(c, kWood) || ColorIsEqual(c, kWoodCut)) return TEX_PLANK;
    return -1;
}

static void TexVert(Vector3 p, int axis, float inv, float offset)
{
    // axis 0: front/back (x,y), 1: sides (z,y), 2: top (x,z)
    const float u = (axis == 1 ? p.z : p.x) * inv;
    const float v = (axis == 2 ? p.z : p.y) * inv;
    rlTexCoord2f(u + offset, v);
    rlVertex3f(p.x, p.y, p.z);
}

static Color VillageFaceTint(Color tint, Vector3 normal)
{
    const float diffuse = fmaxf(0.0f, -Vector3DotProduct(normal, s_look.light.sunDirection));
    const float weight = fminf(1.0f, 0.30f + s_look.light.direct * 0.63f);
    // Residual grounding only: bai_dau_village.fs computes phase diffuse and
    // hemispheric ambient itself, so the bake keeps a faint contact term
    // instead of full directional shading (which would double-shade).
    return ColorLerp(tint, ColorBrightness(tint, -0.28f), weight * (1.0f - diffuse) * 0.35f);
}

static void TexBox(int tex, float x, float y, float z, float w, float h, float d, Color tint)
{
    const float x0 = x - w * 0.5f, x1 = x + w * 0.5f, y0 = y, y1 = y + h, z0 = z - d * 0.5f, z1 = z + d * 0.5f;
    const float inv = 1.0f / kTexMeters[tex];
    // Stable phase per panel, leaving the horizontal thatch/tile courses aligned.
    const float offset = tex == TEX_WALL ? 0.71f * sinf(x * 2.14f + z * 3.29f) : 0.0f;
    rlSetTexture(s_tex[tex].id);
    rlBegin(RL_QUADS);
    const Vector3 f[5][4] = {
        {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}},
        {{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}},
        {{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}},
        {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}},
        {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}},
    };
    static const int axes[5] = {0, 0, 1, 1, 2};
    static const Vector3 normals[5] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}};
    for (int i = 0; i < 5; ++i) {
        const Color face = VillageFaceTint(tint, normals[i]);
        for (int k = 0; k < 4; ++k) {
            const Color tone = tex == TEX_WALL && k < 2 && i != 4 ? ColorBrightness(face, -0.09f) : face;
            rlColor4ub(tone.r, tone.g, tone.b, tone.a);
            TexVert(f[i][k], axes[i], inv, offset);
        }
    }
    rlEnd();
    rlSetTexture(0);
}

static void Box(float x, float y, float z, float w, float h, float d, Color color)
{
    const int tex = TexForColor(color);
    if (tex >= 0 && s_tex[tex].id != 0) {
        const Color base = tex == TEX_WALL ? (Color){235, 226, 211, 255}
                         : ColorIsEqual(color, kWoodCut) ? (Color){206, 181, 149, 255}
                         : (Color){153, 124, 100, 255};
        TexBox(tex, x, y, z, w, h, d, PhaseColor(base));
        return;
    }
    DrawCube((Vector3){x, y + h * 0.5f, z}, w, h, d, PhaseColor(color));
}

static void Post(Vector3 a, Vector3 b, float bottom, float top, Color color)
{
    DrawCylinderEx(a, b, bottom, top, 7, PhaseColor(color));
}

static void DrawOfferingStone(void)
{
    const Vector3 ground = BaiDau_GetAnchor(BAI_DAU_OFFERING_STONE);
    enum { SIDES = 10 };
    static const float radii[] = {0.76f, 0.88f, 0.67f, 0.48f};
    static const float heights[] = {-0.06f, 0.18f, 0.48f, 0.58f};
    Vector3 ring[4][SIDES];
    const bool textured = s_tex[TEX_STONE].id != 0;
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

    rlCheckRenderBatchLimit(21 * SIDES);
    rlSetTexture(s_tex[TEX_STONE].id);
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
    rlSetTexture(0);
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
        const unsigned h = (unsigned)(i * 2654435761u + (uint32_t)(int32_t)(x0 * 31.0f) * 97u + (uint32_t)(int32_t)(z0 * 17.0f) * 193u);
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

static void FinishBox(VillageTex tex, float x, float y, float z, float w, float h, float d,
                      Color tint, Color fallback)
{
    if (s_tex[tex].id) TexBox(tex, x, y, z, w, h, d, PhaseColor(tint));
    else Box(x, y, z, w, h, d, fallback);
}

// Split a facade span at its openings first, then fit whole timber bays
// into each remaining span. The framing follows the infill dimensions.
static void Wall(float x, float z, float w, float d, float h, bool build)
{
    if (w <= 0.0f || d <= 0.0f) return;
    if (build) {
        AddSolid(x, z, w * 0.5f, d * 0.5f, YARD_Y + h, false);
        return;
    }

    const bool alongX = w >= d;
    const float span = alongX ? w : d;
    const float thickness = alongX ? d : w;
    const int bays = (int)ceilf(span / 2.65f);
    const float bay = span / bays;
    const float base = fminf(h * 0.25f, 0.27f);
    const float head = fminf(h * 0.18f, 0.18f);
    for (int i = 0; i < bays; ++i) {
        const float offset = (i + 0.5f) * bay - span * 0.5f;
        const float px = x + (alongX ? offset : 0.0f);
        const float pz = z + (alongX ? 0.0f : offset);
        const float variation = UnitHash((uint32_t)(int32_t)(x * 17.0f + z * 29.0f) + 31u * (uint32_t)i);
        const Color clay = ColorLerp((Color){202, 198, 184, 255}, (Color){234, 231, 217, 255}, variation);
        const float pw = alongX ? bay : thickness;
        const float pd = alongX ? thickness : bay;
        FinishBox(TEX_WALL, px, YARD_Y + base, pz, pw, h - base - head, pd, clay, kWattle);
    }
    const float lower = thickness + 0.055f;
    Box(x, YARD_Y, z, alongX ? w : lower, base, alongX ? lower : d, kWood);
    Box(x, YARD_Y + h - head, z, alongX ? w : lower, head, alongX ? lower : d, kWoodCut);
    for (int i = 0; i <= bays; ++i) {
        const float t = bay * i - span * 0.5f;
        const float post = (i == 0 || i == bays) ? 0.12f : 0.16f;
        Box(x + (alongX ? t : 0.0f), YARD_Y + base, z + (alongX ? 0.0f : t),
            alongX ? post : lower + 0.018f, h - base, alongX ? lower + 0.018f : post, kWood);
    }
}

static void UtilityWalls(float x, float z, float w, float d, float h)
{
    Wall(x, z - d * 0.5f, w, 0.18f, h, false);
    Wall(x, z + d * 0.5f, w, 0.18f, h, false);
    Wall(x - w * 0.5f, z, 0.18f, d, h, false);
    Wall(x + w * 0.5f, z, 0.18f, d, h, false);
    PlinthRing(x, z, w, d, 0.0f, 0.0f);
    CornerPosts(x, z, w, d, h);
}

static void TimberColumn(float x, float base, float z, float top, float radius)
{
    const float pad = radius * 2.6f;
    FinishBox(TEX_STONE, x, base, z, pad, 0.13f, pad, (Color){159, 157, 144, 255}, kStone);

    const int sides = 12;
    const float low = base + 0.12f, high = top - 0.10f;
    const float circumference = 2.0f * PI * radius;
    const Color timber = PhaseColor(s_tex[TEX_PLANK].id ? (Color){168, 138, 111, 255} : kWood);
    rlCheckRenderBatchLimit(4 * sides);
    rlSetTexture(s_tex[TEX_PLANK].id);
    rlBegin(RL_QUADS);
    for (int i = 0; i < sides; ++i) {
        const float u0 = (float)i / sides, u1 = (float)(i + 1) / sides;
        const Vector2 a = {cosf(2.0f * PI * u0), sinf(2.0f * PI * u0)};
        const Vector2 b = {cosf(2.0f * PI * u1), sinf(2.0f * PI * u1)};
        const Vector3 normal = Vector3Normalize((Vector3){a.x + b.x, 0, a.y + b.y});
        const Color face = VillageFaceTint(timber, normal);
        const float scale = 1.0f / kTexMeters[TEX_PLANK];
        const float start = u0 * circumference * scale, end = u1 * circumference * scale;
        const float lower = (high - low) * scale;
        const Color foot = ColorBrightness(face, -0.08f);
        rlColor4ub(foot.r, foot.g, foot.b, foot.a);
        rlTexCoord2f(start, lower);
        rlVertex3f(x + radius * a.x, low, z + radius * a.y);
        rlColor4ub(face.r, face.g, face.b, face.a);
        rlTexCoord2f(start, 0.0f);
        rlVertex3f(x + radius * 0.81f * a.x, high, z + radius * 0.81f * a.y);
        rlTexCoord2f(end, 0.0f);
        rlVertex3f(x + radius * 0.81f * b.x, high, z + radius * 0.81f * b.y);
        rlColor4ub(foot.r, foot.g, foot.b, foot.a);
        rlTexCoord2f(end, lower);
        rlVertex3f(x + radius * b.x, low, z + radius * b.y);
    }
    rlEnd();
    rlSetTexture(0);
    Box(x, top - 0.20f, z, pad * 0.92f, 0.16f, pad * 0.85f, kWoodCut);
}

typedef enum { ROOF_THATCH, ROOF_HOME, ROOF_CLAY, ROOF_DINH } RoofStyle;

typedef struct {
    Vector3 a, b, topA, topB;
    float rise, cornerLift, pitchCurve, courseDepth;
    int rows;
} RoofPatch;

static Vector3 RoofPoint(RoofPatch patch, float u, float t, float lap)
{
    const Vector3 eave = Vector3Lerp(patch.a, patch.b, u);
    const Vector3 ridge = Vector3Lerp(patch.topA, patch.topB, u);
    Vector3 point = Vector3Lerp(eave, ridge, t);
    const float end = 1.0f - 4.0f * u * (1.0f - u);
    point.y += patch.pitchCurve * patch.rise * (t * t - t);
    point.y += patch.cornerLift * end * end * (1.0f - t) * (1.0f - t);
    // Hipped ends share exactly the same elevation along each adjoining hip.
    point.y += lap * patch.courseDepth * (0.35f + 0.65f * 4.0f * u * (1.0f - u));
    return point;
}

static void RoofVertex(Vector3 p, float u, float v)
{
    rlTexCoord2f(u, v);
    rlVertex3f(p.x, p.y, p.z);
}

static void RoofFace(RoofPatch patch, VillageTex tex, Color tint, bool near, float underside)
{
    const float inv = 1.0f / kTexMeters[tex];
    const float width = Vector3Distance(patch.a, patch.b);
    const Vector3 axis = Vector3Scale(Vector3Subtract(patch.b, patch.a), 1.0f / width);
    const float slope = Vector3Distance(Vector3Lerp(patch.a, patch.b, 0.5f),
                                        Vector3Lerp(patch.topA, patch.topB, 0.5f));
    const int cols = near ? (int)Clamp(ceilf(width / 0.78f), 4.0f, 24.0f) : 4;
    const int rows = patch.rows;

    rlCheckRenderBatchLimit(4 * cols * rows);
    rlSetTexture(s_tex[tex].id);
    rlBegin(RL_QUADS);
    for (int row = 0; row < rows; ++row) {
        const float t0 = (float)row / rows, t1 = (float)(row + 1) / rows;
        const float lap0 = row == 0 ? 0.0f : (row % 2 == 0 ? 0.35f : 1.0f);
        const float lap1 = row + 1 == rows ? 0.0f : ((row + 1) % 2 == 0 ? 0.35f : 1.0f);
        const Color tone = ColorBrightness(tint, (UnitHash((uint32_t)row + 431u) - 0.5f) * (near ? 0.08f : 0.025f));
        rlColor4ub(tone.r, tone.g, tone.b, tone.a);
        for (int col = 0; col < cols; ++col) {
            const float u0 = (float)col / cols, u1 = (float)(col + 1) / cols;
            // Keep the same hip profile on adjacent faces regardless of their bay counts.
            const float verticesU[] = {u0, u1, u1, u0};
            const float verticesT[] = {t0, t0, t1, t1};
            const float verticesLap[] = {lap0, lap0, lap1, lap1};
            for (int i = 0; i < 4; ++i) {
                const int vertex = underside > 0.0f ? 3 - i : i;
                const float u = verticesU[vertex], t = verticesT[vertex];
                Vector3 point = RoofPoint(patch, u, t, verticesLap[vertex] * 4.0f * u * (1.0f - u));
                point.y -= underside;
                RoofVertex(point, Vector3DotProduct(Vector3Subtract(point, patch.a), axis) * inv,
                           slope * (1.0f - t) * inv);
            }
        }
    }
    rlEnd();
    rlSetTexture(0);
}

static void RoofEave(RoofPatch patch, VillageTex tex, float thickness, Color tint, bool near)
{
    const float width = Vector3Distance(patch.a, patch.b);
    const int count = near ? (int)Clamp(ceilf(width / 0.78f), 4.0f, 24.0f) : 4;
    const float scale = 1.0f / kTexMeters[tex];
    rlCheckRenderBatchLimit(4 * count);
    rlSetTexture(s_tex[tex].id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    for (int i = 0; i < count; ++i) {
        const float u = (float)i / count, next = (float)(i + 1) / count;
        Vector3 a = RoofPoint(patch, u, 0.0f, 0.0f);
        Vector3 b = RoofPoint(patch, next, 0.0f, 0.0f);
        RoofVertex(b, next * width * scale, 0.0f);
        RoofVertex(a, u * width * scale, 0.0f);
        a.y -= thickness;
        b.y -= thickness;
        RoofVertex(a, u * width * scale, thickness * scale);
        RoofVertex(b, next * width * scale, thickness * scale);

    }
    rlEnd();
    rlSetTexture(0);
}

static void Roof(float x, float y, float z, float w, float d, float rise, RoofStyle style)
{
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const bool near = Vector3DistanceSqr(eye, (Vector3){x, y, z}) < 95.0f * 95.0f;
    const bool home = style == ROOF_HOME;
    const bool thatch = style == ROOF_THATCH || home;
    const VillageTex tex = thatch ? TEX_THATCH : TEX_TILE;
    const Color base = thatch ? (Color){225, 218, 197, 255} : (Color){229, 225, 217, 255};
    const Color ridgeColor = thatch ? (Color){137, 116, 75, 255} : (Color){79, 72, 65, 255};
    const float hip = w * (style == ROOF_DINH ? 0.36f : home ? 0.45f : 0.39f);
    const float lift = style == ROOF_DINH ? 0.46f : thatch ? 0.035f : 0.10f;
    const float curve = style == ROOF_DINH ? 0.50f : home ? -0.46f : thatch ? -0.22f : 0.24f;
    const float thickness = home ? 0.29f : thatch ? 0.23f : 0.13f;
    const Vector3 ridgeL = {x - hip, y + rise, z}, ridgeR = {x + hip, y + rise, z};
    const Vector3 corners[] = {
        {x - w * 0.5f, y, z + d * 0.5f}, {x + w * 0.5f, y, z + d * 0.5f},
        {x + w * 0.5f, y, z - d * 0.5f}, {x - w * 0.5f, y, z - d * 0.5f},
    };
    const Vector3 ridges[] = {ridgeL, ridgeR, ridgeR, ridgeL};
    for (int side = 0; side < 4; ++side) {
        const int next = (side + 1) % 4;
        const RoofPatch patch = {corners[side], corners[next], ridges[side], ridges[next],
                                 rise, lift, curve, near ? (thatch ? 0.065f : 0.028f) : 0.0f, near ? 12 : 5};
        const Color surface = s_tex[tex].id ? base : thatch ? kThatch : ridgeColor;
        const float shade = side == 0 ? 0.0f : side == 2 ? -0.19f : -0.10f;
        RoofFace(patch, tex, PhaseColor(ColorBrightness(surface, shade)), near, 0.0f);
        if (!s_villageCaster.id && eye.y <= y + rise && near)
            RoofFace(patch, TEX_PLANK, PhaseColor((Color){118, 97, 78, 255}), near, thickness);
        // Segment the eave using the same vertices as the roof to avoid gaps.
        RoofEave(patch, tex, thickness, PhaseColor(ColorBrightness(surface, shade - 0.21f)), near);
        if (style == ROOF_DINH) {
            Vector3 a = RoofPoint(patch, 0.0f, 0.0f, 0.0f);
            for (int i = 1; i <= patch.rows; ++i) {
                const Vector3 b = RoofPoint(patch, 0.0f, (float)i / patch.rows, 0.0f);
                Post(a, b, 0.080f, 0.075f, ridgeColor);
                a = b;
            }
        }
        if (near && (side == 0 || side == 2)) {
            const int rafters = (int)ceilf(w / 0.76f);
            for (int i = 1; i < rafters; ++i) {
                Vector3 tail = RoofPoint(patch, (float)i / rafters, 0.035f, 0.0f);
                Box(tail.x, tail.y - thickness - 0.13f, tail.z, 0.10f, 0.14f, 0.44f, kWoodCut);
            }
        }
    }
    const int caps = !thatch && near ? (int)ceilf(2.0f * hip / 0.62f) : 1;
    for (int i = 0; i < caps; ++i) {
        Vector3 a = Vector3Lerp(ridgeL, ridgeR, (float)i / caps);
        Vector3 b = Vector3Lerp(ridgeL, ridgeR, (float)(i + 1) / caps);
        b.x += i + 1 < caps ? 0.018f : 0.0f;
        Post(a, b, thatch ? 0.12f : 0.13f, thatch ? 0.12f : 0.11f, ridgeColor);
    }
    if (style == ROOF_DINH) {
        for (int side = -1; side <= 1; side += 2) {
            const float end = x + side * hip;
            const Vector3 a = {end, y + rise, z};
            const Vector3 b = {end + side * 0.28f, y + rise + 0.04f, z};
            const Vector3 c = {end + side * 0.48f, y + rise + 0.19f, z};
            Post(a, b, 0.15f, 0.11f, ridgeColor);
            Post(b, c, 0.11f, 0.055f, ridgeColor);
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
    // A camera cutaway does not remove the physical roof from either light pass.
    const bool open = !build && !s_villageCaster.id && s_openHall == hall;
    const float lowWall = open ? 0.74f : hall->wallHeight;

    if (!build) FinishBox(TEX_PLANK, hall->x, YARD_Y - 0.04f, hall->z, hall->width, 0.08f, hall->depth,
                          (Color){161, 137, 114, 255}, kWoodCut);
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
        Box(right + 0.08f, YARD_Y + 0.94f, zm, 0.14f, 1.12f, 0.27f, kWood);
        Box(hall->windowX, YARD_Y + 1.97f, zm, hall->windowWidth + 0.36f, 0.13f, 0.28f, kWoodCut);
        if (!open && !DrawArch(ARCH_SHUTTER_BAMBOO,
                (Vector3){hall->windowX, YARD_Y + 0.94f, zm - 0.04f}, 180.0f,
                (Vector3){hall->windowWidth / 2.7f, 1.0f, 1.0f})) {
            // Top-hinged leaf, held open by a short bamboo prop.
            const float hinge = YARD_Y + 1.98f;
            rlPushMatrix();
            rlTranslatef(hall->windowX, hinge, zm - 0.15f);
            rlRotatef(59.0f, 1, 0, 0);
            FinishBox(TEX_BAMBOO, 0, -1.0f, 0, hall->windowWidth, 1.0f, 0.055f,
                      (Color){215, 197, 150, 255}, kBamboo);
            Box(0, -1.0f, 0, hall->windowWidth + 0.08f, 0.075f, 0.11f, kWoodCut);
            Box(0, -0.075f, 0, hall->windowWidth + 0.08f, 0.075f, 0.11f, kWoodCut);
            rlPopMatrix();
            Post((Vector3){right - 0.16f, YARD_Y + 1.04f, zm - 0.17f},
                 (Vector3){right - 0.16f, hinge - 0.51f, zm - 0.98f}, 0.027f, 0.027f, kBamboo);
        }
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
        if (!DrawArch(ARCH_DOOR_LEAF,
                 (Vector3){doorLeft + 0.05f, YARD_Y, zp - 0.12f - hall->doorWidth * 0.5f}, 90.0f,
                 (Vector3){hall->doorWidth / 1.65f, 1.0f, 1.0f})) {
            const float edge = doorLeft + 0.095f;
            const float center = zp - hall->doorWidth * 0.46f;
            Box(edge, YARD_Y + 0.05f, center, 0.095f, 2.02f, hall->doorWidth * 0.86f, kWoodCut);
            for (int i = 0; i < 2; ++i)
                Box(edge + 0.06f, YARD_Y + 0.43f + i * 1.13f, center,
                    0.075f, 0.11f, hall->doorWidth * 0.80f, kWood);
        }
        Box(hall->doorX, YARD_Y + 2.15f, zp, hall->doorWidth + 0.23f, hall->wallHeight - 2.15f, 0.18f, kWood);
        Roof(hall->x, YARD_Y + hall->wallHeight, hall->z, hall->width + 1.4f, hall->depth + 1.6f, hall->tiled ? 1.84f : 2.13f,
             hall->tiled ? ROOF_CLAY : ROOF_HOME);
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
    DrawCylinder((Vector3){25.5f, YARD_Y, 41.5f}, 0.94f, 1.03f, 0.83f, 12, PhaseColor(kStone));
    DrawCylinder((Vector3){25.5f, YARD_Y + 0.83f, 41.5f}, 0.67f, 0.67f, 0.01f, 12, PhaseColor((Color){52, 60, 50, 255}));
}

static void DrawVerandaJar(Vector3 at)
{
    if (DrawArch(ARCH_WATER_JAR, at, 0.0f, (Vector3){1, 1, 1})) return;
    const Color clay = {116, 88, 64, 255};
    static const float height[] = {0.0f, 0.12f, 0.37f, 0.56f, 0.65f, 0.69f};
    static const float radii[] = {0.18f, 0.25f, 0.31f, 0.26f, 0.18f, 0.20f};
    const int sides = 16;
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
    const RoofPatch patch = {left, right, {left.x, high, inner}, {right.x, high, inner},
                             high - y, 0.013f, 0.22f, 0.022f, 7};
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const bool near = Vector3DistanceSqr(eye, (Vector3){x, y, outer}) < 95.0f * 95.0f;
    const Color surface = s_tex[TEX_TILE].id ? (Color){220, 214, 204, 255} : kTile;
    RoofFace(patch, TEX_TILE, PhaseColor(surface), near, 0.0f);
    RoofEave(patch, TEX_TILE, 0.14f, PhaseColor(ColorBrightness(surface, -0.20f)), near);
    if (!s_villageCaster.id && eye.y < y + 0.43f)
        RoofFace(patch, TEX_PLANK, PhaseColor((Color){108, 91, 73, 255}), near, 0.14f);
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
    const float inv = 1.0f / kTexMeters[TEX_EARTH];
    const Vector3 center = CakeYardPoint(52.0f, 20.0f);
    Vector3 core[29], edge[29];
    const Color earth = PhaseColor(s_tex[TEX_EARTH].id ? (Color){201, 208, 207, 194}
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

    rlCheckRenderBatchLimit(9 * segments);
    rlSetTexture(s_tex[TEX_EARTH].id);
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
    rlSetTexture(0);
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
    DrawCylinder((Vector3){at.x, at.y + 0.91f, at.z}, 0.35f, 0.34f, 0.035f, 16, PhaseColor(kWoodCut));
}

static void DrawCakeYard(void)
{
    if (!s_villageCaster.id) DrawCakeYardGround();
    UtilityWalls(57.0f, 17.8f, 2.5f, 6.6f, 2.17f);
    Roof(56.5f, YARD_Y + 2.17f, 17.8f, 6.9f, 8.1f, 1.32f, ROOF_THATCH);
    for (int i = 0; i < 3; ++i) TimberColumn(53.75f, YARD_Y, 14.9f + 2.9f * i, YARD_Y + 2.19f, 0.105f);
    Box(53.75f, YARD_Y + 2.01f, 17.8f, 0.17f, 0.15f, 6.15f, kWood);
    DrawCakeHearth((Vector3){54.65f, YARD_Y, 15.04f});
    const Color cane = {120, 112, 70, 255};
    const Color lash = {137, 108, 73, 255};
    const float beam = YARD_Y + 2.25f;
    for (int side = 0; side < 2; ++side) {
        const float z = side == 0 ? 16.3f : 23.6f;
        Post((Vector3){45.7f, beam - 0.06f, z}, (Vector3){52.6f, beam - 0.06f, z}, 0.055f, 0.049f, cane);
        for (int i = 0; i < 4; ++i) {
            const float x = 46.0f + 2.1f * i;
            Post((Vector3){x, YARD_Y, z}, (Vector3){x, beam + 0.11f, z}, 0.073f, 0.053f, cane);
            Post((Vector3){x, beam - 0.13f, z}, (Vector3){x, beam - 0.035f, z}, 0.082f, 0.079f, lash);
        }
    }
    for (int i = 0; i < 9; ++i) {
        const float x = 46.0f + 0.79f * i;
        Post((Vector3){x, beam, 16.12f}, (Vector3){x, beam, 23.78f}, 0.037f, 0.034f, cane);
    }
    for (int i = 1; i < 5; ++i) {
        const float z = 16.3f + 1.46f * i;
        Post((Vector3){45.85f, beam + 0.05f, z}, (Vector3){52.47f, beam + 0.05f, z}, 0.028f, 0.024f, cane);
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

static void DrawTrainingYardProps(void)
{
    const float x = 22.6f, y = YARD_Y, z = -8.0f;
    const int sides = 16;
    const Color straw = PhaseColor(s_tex[TEX_THATCH].id ? (Color){239, 225, 193, 255}
                                                        : (Color){167, 133, 75, 255});
    rlCheckRenderBatchLimit(4 * sides);
    rlSetTexture(s_tex[TEX_THATCH].id);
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
    rlSetTexture(0);
    DrawCylinder((Vector3){x, y + 1.43f, z}, 0.361f, 0.364f, 0.025f, sides,
                 PhaseColor((Color){186, 154, 90, 255}));
    const Color twine = {110, 86, 54, 255};
    for (int i = 0; i < 3; ++i) {
        const float offset = 0.27f + i * 0.47f;
        const float radius = Lerp(0.44f, 0.36f, offset / 1.45f);
        DrawCylinder((Vector3){x, y + offset, z}, radius + 0.010f, radius + 0.011f, 0.035f,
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
        DrawCylinderEx(Vector3Add(outer, (Vector3){-i*0.016f, 0, 0}), outer, 0.49f, 0.49f, 24,
                       PhaseColor(hide));
    }
}

static void DrawDinhForecourt(void)
{
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    if (s_villageCaster.id || Vector3DistanceSqr(eye, (Vector3){17.0f, YARD_Y, -18.0f}) > 70.0f * 70.0f)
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
        DrawCylinder((Vector3){17.0f, floor + 0.91f, -27.48f}, 0.19f, 0.13f, 0.16f, 12, PhaseColor(kTile));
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
    DrawTrainingYardProps();
}

#include "maps/worlds/bai_dau/bai_dau_landmarks.inl"

static void DrawLandmarkTree(Model model)
{
    if (model.meshCount == 0) return;
    if (s_villageCaster.id) {
        Material depth = model.materials[0];
        depth.shader = s_villageCaster;
        DrawMesh(model.meshes[0], depth, model.transform);
    } else {
        DrawVillageMesh(model, PhaseColor(WHITE), s_villageMesh.shader);
    }
}

static Model CreateVillageRiver(void)
{
    enum { STRIPS = 24, ROWS = 1 + (GRID_ROWS - 1) * 2 };
    Mesh mesh = {0};
    mesh.vertexCount = ROWS * (STRIPS + 1);
    mesh.triangleCount = (ROWS - 1) * STRIPS * 2;
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }
    const Color deep = {53, 93, 96, 255}, shallow = {122, 140, 111, 255};
    for (int row = 0; row < ROWS; ++row) {
        const float z = GRID_MIN_Z + row * (GRID_STEP * 0.5f);
        const float bank = RiverBank(z) + GRID_STEP;
        for (int column = 0; column <= STRIPS; ++column) {
            const int i = row * (STRIPS + 1) + column;
            const float remaining = 1.0f - (float)column / STRIPS;
            const float x = Lerp(GRID_MIN_X, bank, 1.0f - remaining * remaining);
            const float depth = fmaxf(0.0f, WATER_Y - GetGroundHeightLamKinhMap(x, z));
            const Color base = ColorLerp(shallow, deep, Smooth(0.02f, 1.9f, depth));
            mesh.vertices[i * 3] = x;
            mesh.vertices[i * 3 + 1] = WATER_Y;
            mesh.vertices[i * 3 + 2] = z;
            mesh.texcoords[i * 2] = depth;
            mesh.texcoords[i * 2 + 1] = -0.416f * sinf((z + 29.0f) * 0.032f);
            mesh.colors[i * 4] = base.r;
            mesh.colors[i * 4 + 1] = base.g;
            mesh.colors[i * 4 + 2] = base.b;
            mesh.colors[i * 4 + 3] = 255;
        }
    }
    unsigned short *index = mesh.indices;
    for (int row = 0; row < ROWS - 1; ++row) {
        for (int col = 0; col < STRIPS; ++col) {
            const unsigned short a = (unsigned short)(row * (STRIPS + 1) + col);
            const unsigned short c = (unsigned short)(a + STRIPS + 1);
            *index++ = a; *index++ = c; *index++ = (unsigned short)(a + 1);
            *index++ = (unsigned short)(a + 1); *index++ = c; *index++ = (unsigned short)(c + 1);
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static void UploadWaterUniforms(Vector3 eye)
{
    if (!s_villageWater.shader.id) return;
    const BaiDauLighting light = s_look.light;
    const Vector3 sky = {light.sky.r / 255.0f, light.sky.g / 255.0f, light.sky.b / 255.0f};
    const Vector3 sun = Vector3Scale((Vector3){light.sun.r / 255.0f, light.sun.g / 255.0f,
                                              light.sun.b / 255.0f}, light.direct * (1.0f - s_look.moonOcclusion));
    const Vector3 toSun = Vector3Normalize(Vector3Negate(light.sunDirection));
    const Shader shader = s_villageWater.shader;
    SetShaderValue(shader, s_waterEye, &eye, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s_waterSky, &sky, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s_waterSun, &sun, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s_waterToSun, &toSun, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s_waterTime, &s_time, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, s_waterWake, &s_wake, SHADER_UNIFORM_VEC4);
    Vector2 travel = FogVolume_GetWindTravel();
    SetShaderValue(shader, s_waterWind, &travel, SHADER_UNIFORM_VEC2);
}

static void DrawRiver(Vector3 eye)
{
    const BoundingBox bounds = {{GRID_MIN_X, WATER_Y - 0.1f, GRID_MIN_Z},
                                {-67.0f + GRID_STEP, WATER_Y + 0.1f, GRID_MAX_Z}};
    if (s_villageRiver.meshCount > 0 && MapProp_IsBoxVisible(bounds)) {
        BeginVillageReceiver(s_villageWater, false);
        UploadWaterUniforms(eye);
        DrawVillageMesh(s_villageRiver, PhaseColor(WHITE), s_villageWater.shader);
        if (s_villageWater.shader.id) EndShaderMode();
    }

}

static Vector2 RegionalSegmentNormal(int segment)
{
    const Vector2 delta = Vector2Subtract(kRegionalRiver[segment + 1], kRegionalRiver[segment]);
    const Vector2 dir = Vector2Normalize(delta);
    return (Vector2){-dir.y, dir.x};
}

// Miter-joined ribbon under the village water shader (fresnel, sun glint,
// depth shoaling). Texcoord.x carries the same depth proxy as the village
// river mesh so RiverSurface shoal fading matches both surfaces.
static Model CreateRegionalRiver(void)
{
    enum { COLS = 9 };
    const int pointCount = (int)(sizeof(kRegionalRiver) / sizeof(kRegionalRiver[0]));
    const float halfWidth = 114.0f;
    Mesh mesh = {0};
    mesh.vertexCount = pointCount * COLS;
    mesh.triangleCount = (pointCount - 1) * (COLS - 1) * 2;
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }
    const Color shallow = {96, 128, 122, 255};
    const Color deep = {52, 92, 104, 255};
    for (int i = 0; i < pointCount; ++i) {
        Vector2 miter;
        float scale = 1.0f;
        if (i == 0) miter = RegionalSegmentNormal(0);
        else if (i == pointCount - 1) miter = RegionalSegmentNormal(pointCount - 2);
        else {
            const Vector2 before = RegionalSegmentNormal(i - 1);
            const Vector2 after = RegionalSegmentNormal(i);
            const Vector2 join = Vector2Add(before, after);
            const float len = Vector2Length(join);
            miter = len > 0.0001f ? Vector2Scale(join, 1.0f / len) : after;
            const float denom = Vector2DotProduct(miter, after);
            scale = Clamp(1.0f / fmaxf(denom, 0.55f), 1.0f, 1.8f);
        }
        const Vector2 offset = Vector2Scale(miter, halfWidth * scale);
        for (int j = 0; j < COLS; ++j) {
            const float u = -1.0f + 2.0f * (float)j / (COLS - 1);

            const int idx = i * COLS + j;
            mesh.vertices[idx * 3] = kRegionalRiver[i].x + offset.x * u;
            mesh.vertices[idx * 3 + 1] = REGIONAL_WATER_Y;
            mesh.vertices[idx * 3 + 2] = kRegionalRiver[i].y + offset.y * u;
            const float bed = GetGroundHeightLamKinhMap(mesh.vertices[idx * 3], mesh.vertices[idx * 3 + 2]);
            const float depth = fmaxf(0.0f, REGIONAL_WATER_Y - bed);
            mesh.texcoords[idx * 2] = depth;
            mesh.texcoords[idx * 2 + 1] = atan2f(-miter.x, miter.y);
            const Color base = ColorLerp(shallow, deep, Smooth(0.02f, 2.2f, depth));
            mesh.colors[idx * 4] = base.r;
            mesh.colors[idx * 4 + 1] = base.g;
            mesh.colors[idx * 4 + 2] = base.b;
            mesh.colors[idx * 4 + 3] = 255;
        }
    }
    unsigned short *index = mesh.indices;
    for (int i = 0; i < pointCount - 1; ++i) {
        for (int j = 0; j < COLS - 1; ++j) {
            const unsigned short a = (unsigned short)(i * COLS + j);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short c = (unsigned short)(a + COLS);
            const unsigned short d = (unsigned short)(c + 1);
            *index++ = a; *index++ = c; *index++ = b;
            *index++ = b; *index++ = c; *index++ = d;
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static void DrawRegionalWater(Vector3 eye)
{
    if (s_regionalRiver.meshCount > 0) {
        BeginVillageReceiver(s_villageWater, false);
        UploadWaterUniforms(eye);
        DrawVillageMesh(s_regionalRiver, s_look.light.propTint, s_villageWater.shader);
        if (s_villageWater.shader.id) EndShaderMode();
        return;
    }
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

static Vector2 ApproachNormal(const Path *path)
{
    const Vector2 d = Vector2Subtract(path->b, path->a);
    return Vector2Normalize((Vector2){d.y, -d.x});
}

static Vector2 ApproachJoin(int left, int right)
{
    const Vector2 a = ApproachNormal(&kApproach[left]), b = ApproachNormal(&kApproach[right]);
    const Vector2 join = Vector2Normalize(Vector2Add(a, b));
    const float width = (kApproach[left].halfWidth + kApproach[right].halfWidth) * 0.5f;
    return Vector2Scale(join, width / fmaxf(0.76f, Vector2DotProduct(join, b)));
}

static Model CreateApproachModel(void)
{
    enum { BANDS = 7, LEGS = sizeof(kApproach) / sizeof(kApproach[0]) };
    static const float offsets[BANDS] = {-1.14f, -0.86f, -0.32f, 0.0f, 0.32f, 0.86f, 1.14f};
    static const unsigned char opacity[BANDS] = {0, 224, 251, 237, 251, 224, 0};
    int steps[LEGS];
    int rows = 1;
    for (int i = 0; i < LEGS; ++i) {
        steps[i] = (int)ceilf(Vector2Distance(kApproach[i].a, kApproach[i].b) / 2.45f);
        rows += steps[i];
    }

    Mesh mesh = {0};
    mesh.vertexCount = rows * BANDS;
    mesh.triangleCount = (rows - 1) * (BANDS - 1) * 2;
    if (mesh.vertexCount > UINT16_MAX) return (Model){0};
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }

    int row = 0;
    float distance = 0.0f;
    for (int leg = 0; leg < LEGS; ++leg) {
        const Path *path = &kApproach[leg];
        const float length = Vector2Distance(path->a, path->b);
        const Vector2 mid = Vector2Scale(ApproachNormal(path), path->halfWidth);
        const Vector2 from = leg > 0 ? ApproachJoin(leg - 1, leg) : mid;
        const Vector2 to = leg + 1 < LEGS ? ApproachJoin(leg, leg + 1) : mid;
        for (int j = leg == 0 ? 0 : 1; j <= steps[leg]; ++j, ++row) {
            const float t = (float)j / steps[leg];
            const Vector2 at = Vector2Lerp(path->a, path->b, t);
            const Vector2 lateral = t < 0.5f ? Vector2Lerp(from, mid, Smooth(0.0f, 0.20f, t))
                                            : Vector2Lerp(mid, to, Smooth(0.80f, 1.0f, t));
            const float along = distance + length * t;
            const float edgeWander = 0.043f * sinf(along * 0.46f) + 0.028f * sinf(along * 1.18f);
            for (int band = 0; band < BANDS; ++band) {
                const float u = offsets[band];
                const Vector2 q = Vector2Add(at, Vector2Scale(lateral, u * (1.0f + edgeWander)));
                const Vector3 ground = Grounded(q.x, q.y);
                const int i = row * BANDS + band;
                mesh.vertices[i * 3] = ground.x;
                mesh.vertices[i * 3 + 1] = ground.y + 0.075f;
                mesh.vertices[i * 3 + 2] = ground.z;
                mesh.texcoords[i * 2] = u * 1.62f;
                mesh.texcoords[i * 2 + 1] = along / 3.8f;
                const bool wheelTrack = band == 2 || band == 4;
                const float lighter = 0.5f + 0.5f * sinf(along * 0.16f + u);
                const Color clay = ColorLerp((Color){134, 94, 71, 255}, (Color){175, 132, 93, 255}, lighter);
                const Color stain = ColorBrightness(clay, wheelTrack ? -0.12f : 0.0f);
                mesh.colors[i * 4] = stain.r;
                mesh.colors[i * 4 + 1] = stain.g;
                mesh.colors[i * 4 + 2] = stain.b;
                const float fade = Smooth(0.0f, 8.0f, along);
                mesh.colors[i * 4 + 3] = (unsigned char)(opacity[band] * fade);
            }
        }
        distance += length;
    }

    unsigned short *index = mesh.indices;
    for (int i = 0; i < rows - 1; ++i) {
        for (int col = 0; col < BANDS - 1; ++col) {
            const unsigned short a = (unsigned short)(i * BANDS + col);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short c = (unsigned short)(a + BANDS);
            const unsigned short d = (unsigned short)(c + 1);
            *index++ = a; *index++ = c; *index++ = b;
            *index++ = b; *index++ = c; *index++ = d;
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static void CreateApproachGrass(void)
{
    enum { GRASS_CAPACITY = 8000 };
    MapMeadowPlacement *tufts = MemAlloc(GRASS_CAPACITY * sizeof(*tufts));
    if (!tufts) return;

    int count = 0;
    for (size_t i = 0; i < sizeof(kApproach) / sizeof(kApproach[0]); ++i) {
        const Path *path = &kApproach[i];
        const Vector2 normal = ApproachNormal(path);
        const int steps = (int)ceilf(Vector2Distance(path->a, path->b) / 2.6f);
        for (int j = 0; j < steps && count < GRASS_CAPACITY; ++j) {
            for (int lane = 0; lane < 8 && count < GRASS_CAPACITY; ++lane) {
                const uint32_t seed = 5701u + (uint32_t)i * 25411u + (uint32_t)j * 101u + (uint32_t)lane * 13u;
                const float t = (j + UnitHash(seed + 501u)) / steps;
                const Vector2 center = Vector2Lerp(path->a, path->b, t);
                const float stride = path->halfWidth + 0.92f + 3.3f * (float)(lane / 2)
                                   + 2.4f * UnitHash(seed + 88u);
                const Vector2 at = Vector2Add(center, Vector2Scale(normal, ((lane & 1) ? -1.0f : 1.0f) * stride));
                if (InsideVillageTerrain(at.x, at.y) || OnApproach(at.x, at.y, path->halfWidth + 0.7f)) continue;

                const float patch = 0.57f + 0.25f * sinf(at.x * 0.15f + at.y * 0.26f)
                                             * cosf(at.x * 0.21f - at.y * 0.06f);
                if (UnitHash(seed) > patch) continue;
                Vector3 ground, slope;
                SampleGroundSurfaceLamKinhMap(at.x, at.y, &ground, &slope);
                if (slope.y < 0.72f || GetWaterInfoLamKinhMap(at.x, at.y, NULL, NULL)) continue;
                const float height = 0.27f + 0.26f * UnitHash(seed + 97u);
                const float radius = 0.20f + 0.16f * UnitHash(seed + 311u);
                tufts[count++] = VillageTuft(ground, height, radius, seed);
            }
        }
    }
    s_approachGrass = MapProp_CreateMeadow(tufts, count, (MapMeadowStyle){
        .rootColor = {31, 47, 24, 255},
        .tipColor = {76, 96, 54, 255},
        .bladesPerClump = 7,
        .bladeSegments = 3,
        .bladeWidthScale = 0.12f,
        .chunkSize = 12.0f,
        .lodDistance = 36.0f,
        .midLodDistance = 24.0f,
        .drawDistance = 110.0f,
        .shadowDistance = 14.0f,
        .growthForm = MAP_MEADOW_GROWTH_GRASS,
        .botanicalVariation = 0.60f,
    });
    TraceLog(LOG_INFO, "LAM_KINH_WOODLAND: approachGrass=%d", s_approachGrass.ready ? count : 0);
    MemFree(tufts);
}

static void DrawApproach(void)
{
    if (s_approachModel.meshCount > 0) {
        BeginVillageReceiver(s_villageApproach, false);
        DrawVillageMesh(s_approachModel, PhaseColor(WHITE), s_villageApproach.shader);
        if (s_villageApproach.shader.id) EndShaderMode();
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

// Bake all earthen paddy banks into one receiver. The shoulders tuck below
// the terrain and the crown tapers into the ground before reaching a road.
static Model CreateRiceDikes(void)
{
    enum { SLICES = 82, BANDS = 5, RIDGES = RICE_FIELDS + 1 };
    static const float lift[BANDS] = {-0.045f, 0.065f, 0.108f, 0.070f, -0.045f};
    Mesh mesh = {0};
    mesh.vertexCount = RIDGES * SLICES * BANDS;
    mesh.vertices = MemAlloc(mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc(mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = MemAlloc(mesh.vertexCount * 4u);
    mesh.indices = MemAlloc(RIDGES * (SLICES - 1) * (BANDS - 1) * 6u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }
    unsigned short *index = mesh.indices;
    for (int field = 0; field < RIDGES; ++field) {
        float previous = 0.0f;
        for (int j = 0; j < SLICES; ++j) {
            const float x = 76.0f + 0.5f * j;
            const float z = RiceFieldStart(field) + 0.13f * sinf(x * 0.53f + field);
            const float width = 0.21f + 0.03f * sinf(x * 0.76f + field);
            const float taper = Smooth(1.1f, 1.9f, VillageRoadClearance(x, z))
                              * Smooth(0.0f, 1.0f, fminf(x - 76.0f, 116.5f - x));
            for (int b = 0; b < BANDS; ++b) {
                const int i = (field * SLICES + j) * BANDS + b;
                const float bz = z + width * (b - 2);
                mesh.vertices[3*i] = x;
                mesh.vertices[3*i + 1] = GetGroundHeightLamKinhMap(x, bz) + Lerp(-0.045f, lift[b], taper);
                mesh.vertices[3*i + 2] = bz;
                mesh.texcoords[2*i] = x / kTexMeters[TEX_EARTH];
                mesh.texcoords[2*i + 1] = bz / kTexMeters[TEX_EARTH];
                const Color tint = ColorLerp((Color){122, 149, 104, 255}, (Color){208, 210, 169, 255},
                                             (b == 2 ? 0.65f : 0.08f) + 0.33f * VillagePatchNoise(x, bz));
                memcpy(&mesh.colors[4*i], &tint, sizeof(tint));
                if (!j || !b || (taper <= 0.0f && previous <= 0.0f)) continue;
                const unsigned short a = (unsigned short)(i - BANDS - 1);
                *index++ = a; *index++ = a + 1; *index++ = i - 1;
                *index++ = i - 1; *index++ = a + 1; *index++ = i;
            }
            previous = taper;
        }
    }
    mesh.triangleCount = (int)(index - mesh.indices) / 3;
    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    if (model.materialCount > 0 && s_tex[TEX_EARTH].id)
        SetMaterialTexture(&model.materials[0], MATERIAL_MAP_DIFFUSE, s_tex[TEX_EARTH]);
    return model;
}

static void DrawRiceFields(void)
{
    if (!s_riceDikes.meshCount) return;
    BeginVillageReceiver(s_villageMesh, false);
    DrawVillageMesh(s_riceDikes, PhaseColor(WHITE), s_villageMesh.shader);
    if (s_villageMesh.shader.id) EndShaderMode();
}

static void DrawMountainSilhouette(void)
{
    static const float profile[] = {14, 25, 33, 49, 47, 64, 63, 69, 57, 40, 46, 29, 22, 17};
    const Color base = ColorLerp(s_look.light.sky, (Color){63, 87, 90, 255}, 0.71f);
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
    const Color eye = ColorLerp(base, s_look.light.sky, s_phase == 6 ? 0.18f : 0.38f);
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

static VillageLook StoryLook(int phase)
{
    return (VillageLook){
        .light = kLighting[phase], .post = kPostProfiles[phase],
        .night = phase >= 5 ? 1.0f : 0.0f, .moonOcclusion = phase == 6 ? 1.0f : 0.0f,
        .godRay = kGodRayByPhase[phase], .cloud = kCloudStrengthByPhase[phase],
        .mist = kMistDensityByPhase[phase],
    };
}

static VillageLook BlendStoryLook(VillageLook a, VillageLook b, float t)
{
    VillageLook out = b;
    out.light.sky = ColorLerp(a.light.sky, b.light.sky, t);
    out.light.propTint = ColorLerp(a.light.propTint, b.light.propTint, t);
    out.light.ambient = ColorLerp(a.light.ambient, b.light.ambient, t);
    out.light.sun = ColorLerp(a.light.sun, b.light.sun, t);
    out.light.direct = Lerp(a.light.direct, b.light.direct, t);
    out.light.fogNear = Lerp(a.light.fogNear, b.light.fogNear, t);
    out.light.fogFar = Lerp(a.light.fogFar, b.light.fogFar, t);
    out.light.fogDensity = Lerp(a.light.fogDensity, b.light.fogDensity, t);
    out.light.fogCoverage = Lerp(a.light.fogCoverage, b.light.fogCoverage, t);
    out.post.exposure = Lerp(a.post.exposure, b.post.exposure, t);
    out.post.contrast = Lerp(a.post.contrast, b.post.contrast, t);
    out.post.saturation = Lerp(a.post.saturation, b.post.saturation, t);
    out.post.bloomIntensity = Lerp(a.post.bloomIntensity, b.post.bloomIntensity, t);
    out.post.bloomThreshold = Lerp(a.post.bloomThreshold, b.post.bloomThreshold, t);
    out.post.bloomKnee = Lerp(a.post.bloomKnee, b.post.bloomKnee, t);
    out.post.bloomScatter = Lerp(a.post.bloomScatter, b.post.bloomScatter, t);
    out.post.hueRestore = Lerp(a.post.hueRestore, b.post.hueRestore, t);
    out.post.highlightProtection = Lerp(a.post.highlightProtection, b.post.highlightProtection, t);
    out.post.gtaoStrength = Lerp(a.post.gtaoStrength, b.post.gtaoStrength, t);
    out.post.shadowTint = Vector3Lerp(a.post.shadowTint, b.post.shadowTint, t);
    out.post.highlightTint = Vector3Lerp(a.post.highlightTint, b.post.highlightTint, t);
    out.post.gtaoTint = Vector3Lerp(a.post.gtaoTint, b.post.gtaoTint, t);
    out.night = Lerp(a.night, b.night, t);
    out.moonOcclusion = Lerp(a.moonOcclusion, b.moonOcclusion, t);
    out.godRay = Lerp(a.godRay, b.godRay, t);
    out.cloud = Lerp(a.cloud, b.cloud, t);
    out.mist = Lerp(a.mist, b.mist, t);
    out.light.sunDirection = Vector3Normalize(Vector3Lerp(a.light.sunDirection, b.light.sunDirection, t));
    return out;
}

static void ApplyStoryLook(void)
{
    const BaiDauLighting *lighting = &s_look.light;
    // The nocturnal key remains above the horizon to light actors. Prevent
    // that key from drawing a daytime sun or forcing global night grading.
    s_sky.nightFloor = s_look.night;
    s_sky.moonOcclusion = s_look.moonOcclusion;
    Environment_SetAmbientColor(lighting->ambient);
    // Pale packed earth reflects enough skylight to keep shaded cloth readable.
    Environment_SetGroundBounceTint((Vector3){0.93f, 0.88f, 0.79f});
    VolumetricFog_SetDistantCoverage(lighting->fogCoverage);
    Environment_SetSunColor(lighting->sun);
    Environment_SetSunDirection(lighting->sunDirection);
    Environment_SetSunIntensity(lighting->direct);
    Environment_SetShadowColor((Color){21, 27, 33, 122});
    const EnvFogConfig fog = {
        .color = lighting->sky,
        .start = lighting->fogNear,
        .end = lighting->fogFar,
        .density = lighting->fogDensity,
        .enabled = true,
    };
    const AtmosphereProfile atmosphere = Environment_DeriveAtmosphere(fog, lighting->direct);
    Environment_SetAtmosphereProfile(&atmosphere);
    VolumetricFog_SetGodRayIntensity(s_look.godRay);
    const EnvCloudShadowConfig cloud = {
        .enabled = s_look.cloud > 0.0f,
        .strength = s_look.cloud,
        .worldSize = 150.0f,
        .planeHeight = 90.0f,
        .coverage = 0.42f,
        .softness = 0.30f,
        .windSpeedScale = 0.70f,
    };
    Environment_SetCloudShadowConfig(&cloud);
    PostFX_SetMapProfile(s_look.post);
    for (int i = 0; i < s_mistCount; ++i) {
        LocalFogVolume volume = s_mistBase[i];
        if (s_look.moonOcclusion > 0.0f && i >= 6) {
            // Repurpose the two dry-bed wisps for the procession. The bank
            // feeds an unbroken low layer along the route to the banyan.
            const float x = i == 6 ? -41.0f : -15.0f;
            const float z = i == 6 ? -25.0f : -19.0f;
            // Fade out at the dry bed and in at the procession, avoiding
            // a visible sideways sweep of the entire volume through homes.
            const float t = s_look.moonOcclusion;
            if (t > 0.5f) {
                volume.position = Grounded(x, z);
                volume.position.y += 0.60f;
                volume.extents = (Vector3){22.5f, 1.32f, 12.0f};
                volume.density = i == 6 ? 0.026f : 0.015f;
            }
            volume.density *= fabsf(2.0f * t - 1.0f);
        }
        volume.color = ColorLerp((Color){232, 236, 233, 255}, lighting->sky, 0.45f);
        volume.density *= s_look.mist;
        FogVolume_Update(s_mistIds[i], &volume);
    }
}

void BaiDau_SetStoryLighting(int phase)
{
    if (phase < 0 || phase >= (int)(sizeof(kLighting) / sizeof(kLighting[0]))) return;
    if (s_storyLightingSet && phase == s_phase) return;
    // Story time advances one phase at a time. Loads, backwards time skips
    // and deterministic fixtures need an immediate reset instead.
    const bool blend = s_storyLightingSet && s_time > 0.0f && phase == s_phase + 1 &&
                       !getenv("WUXING_BAI_DAU_PHASE");
    s_storyLightingSet = true;
    s_phase = phase;
    if (blend) {
        s_lookFrom = s_look;
        s_lookProgress = 0.0f;
        return;
    }
    s_lookProgress = 1.0f;
    s_look = StoryLook(phase);
    ApplyStoryLook();
    EnvShadow_InvalidateStaticCache();
    VolumetricFog_InvalidateTemporal();
    SceneTargets_InvalidateViewHistory();
}

Color BaiDau_GetSkyColor(void)
{
    return s_look.light.sky;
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

static bool VillageInCapture(Vector3 focus, float extent, float x, float z, float radius)
{
    // Include a margin for the light-space projection of tall roof edges.
    const float limit = extent * 1.42f + radius + 12.0f;
    return fabsf(focus.x - x) <= limit && fabsf(focus.z - z) <= limit;
}

// Keep camera and shadow lists separate. These bounds include the training
// yard, awnings, secondary structures and the trellis beyond the bakery.
typedef struct {
    BoundingBox bounds;
    void (*draw)(void);
    Vector4 lamp; // xyz center, w is the second wick X (same X for a single lamp).
} VillageGroup;

static const VillageGroup kGroups[] = {
    {{{-7,-2,-41},{42,15,6}}, DrawDinh, {11.7f,1.10f,-20.8f,22.2f}},
    {{{40,-2,10},{65,10,30}}, DrawCakeYard, {54.65f,0.70f,15.04f,54.65f}},
    {{{9,-2,24},{34,10,47}}, DrawHouse, {16.7f,1.13f,34.6f,16.7f}},
    {{{-21,-2,-49},{5,10,-26}}, DrawWorkshop, {-9.17f,1.45f,-39.42f,-9.17f}},
    {{{-62,-2,-30},{-58,4,-26}}, DrawOfferingStone, {0,0,0,0}},
};

static void DrawVillageCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;

    Vector3 focus;
    float extent;
    EnvShadow_GetActiveCaptureBounds(&focus, &extent);
    s_villageCaster = depth;
    BeginShaderMode(depth);
    const Matrix lightVP = EnvShadow_GetLightVP();
    for (size_t i = 0; i < sizeof(kGroups) / sizeof(kGroups[0]); ++i)
        if (staticPass || MapProp_IsBoxInLight(kGroups[i].bounds, lightVP)) kGroups[i].draw();
    if (VillageInCapture(focus, extent, 2.0f, -18.8f, 8.0f)) DrawLandmarkTree(s_dinhBanyan);
    if (VillageInCapture(focus, extent, -60.6f, -35.3f, 7.0f)) DrawLandmarkTree(s_riverBanyan);
    if (VillageInCapture(focus, extent, -51.0f, -75.0f, 8.0f)) DrawLandmarkTree(s_guavaTree);
    EndShaderMode();
    s_villageCaster = (Shader){0};

    if (VillageInCapture(focus, extent, 0.0f, 0.0f, 120.0f)) {
        MapProp_DrawRockSystemShadowCasters(&s_villageRocks, depth);
        MapProp_DrawFloraShadowCasters(&s_flora);
        if (s_rice.ready) MapProp_DrawMeadowShadowCasters(&s_rice, (Vector3){0},
                                                          s_time, s_flora.windDirection, kRiceWind);
    }
    if (s_approachGrass.ready)
        MapProp_DrawMeadowShadowCasters(&s_approachGrass, (Vector3){0}, s_time, (Vector2){0.77f, 0.41f}, 0.074f);
    if (s_forest.ready)
        MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.77f, 0.41f}, 0.22f);
}

static void DrawVillageShadowCasters(Shader depth, void *user)
{
    (void)user;
    DrawVillageCasters(depth, false);
}

void LamKinh_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    EnvShadow_SetFocus(camera.target, 38.0f);
    // World-fixed static layer for the village core: without it, building
    // shadows only exist inside the 38 m dynamic box around the camera
    // target and wash out at its edge fade in wide views.
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture((Vector3){5.0f, 0.0f, -15.0f}, 105.0f);
        if (EnvShadow_IsCapturing()) {
            DrawVillageCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

// Persistent river/stream mist. Phase color/density are refreshed from
// BaiDau_SetStoryLighting; base structs keep the authored density.
static void AddVillageMist(LocalFogVolume volume)
{
    if (s_mistCount >= (int)(sizeof(s_mistIds) / sizeof(s_mistIds[0]))) return;
    const int id = FogVolume_Create(&volume);
    if (!id) return;
    s_mistBase[s_mistCount] = volume;
    s_mistIds[s_mistCount++] = id;
    FogVolume_SetAdvection(id, &(FogVolumeAdvection){
        .mode = FOG_ADVECT_WIND, .speed = 0.14f, .noiseScale = 0.23f, .strength = 0.52f,
    });
}

static void CreateRiverMist(void)
{
    s_mistCount = 0;
    static const float bankZ[] = {-68.0f, -44.0f, -20.0f, 4.0f, 28.0f, 52.0f};
    for (size_t i = 0; i < sizeof(bankZ) / sizeof(bankZ[0]) && s_mistCount < 8; ++i) {
        const float x = RiverBank(bankZ[i]) + 2.0f;
        // Cylinders discard the Z radius. Ellipsoids overlap at half
        // weight on the bank even where the path curves between centres.
        AddVillageMist((LocalFogVolume){
            .shape = FOG_SHAPE_SPHERE,
            .position = {x, WATER_Y + 0.90f, bankZ[i]},
            .extents = {13.0f, 1.08f, 20.0f},
            .color = {232, 236, 233, 255},
            .density = 0.026f,
            .edgeSoftness = 0.68f,
            .active = true,
        });
    }
    static const float streamX[] = {-38.0f, -52.0f};
    for (size_t i = 0; i < sizeof(streamX) / sizeof(streamX[0]) && s_mistCount < 8; ++i) {
        const float z = StreamZ(streamX[i]);
        AddVillageMist((LocalFogVolume){
            .shape = FOG_SHAPE_SPHERE,
            .position = {streamX[i], Grounded(streamX[i], z).y + 0.55f, z},
            .extents = {11.0f, 0.68f, 6.0f},
            .color = {232, 236, 233, 255},
            .density = 0.018f,
            .edgeSoftness = 0.68f,
            .active = true,
        });
    }
    TraceLog(LOG_INFO, "LAM_KINH_MIST: volumes=%d", s_mistCount);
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
    s_villageMesh = LoadVillageShader(NULL, false);
    s_villageTerrain = LoadVillageShader("#define BAI_DAU_TERRAIN 1\n", false);
    s_villageBatch = LoadVillageShader("#define BAI_DAU_BATCH 1\n", true);
    s_villageWater = LoadVillageShader("#define BAI_DAU_WATER 1\n", false);
    s_villageApproach = LoadVillageShader("#define BAI_DAU_APPROACH 1\n", false);
    s_villageRegion = LoadVillageShader("#define BAI_DAU_REGION 1\n", false);
    const char *debug = getenv("WUXING_BAI_DAU_DEBUG");
    s_villageDebug = debug && debug[0] >= '1' && debug[0] <= '9' && !debug[1] ? debug[0] - '0' : 0;
    if (s_villageWater.shader.id) {
        const Shader water = s_villageWater.shader;
        s_waterEye = GetShaderLocation(water, "u_waterEye");
        s_waterSky = GetShaderLocation(water, "u_waterSky");
        s_waterSun = GetShaderLocation(water, "u_waterSun");
        s_waterToSun = GetShaderLocation(water, "u_waterToSun");
        s_waterTime = GetShaderLocation(water, "u_waterTime");
        s_waterWake = GetShaderLocation(water, "u_waterWake");
        s_waterWind = GetShaderLocation(water, "u_waterWind");
    }
    s_terrain = CreateTerrain();
    s_ready = s_terrain.meshCount > 0;
    s_time = 0.0f;
    s_solidCount = 0;
    s_openHall = NULL;
    s_cameraValid = false;
    s_focus = BaiDau_GetAnchor(BAI_DAU_CAKE);
    s_lastFocus = s_focus;
    s_wake = (Vector4){0};
    if (s_ready) {
        CreateVillageFlora();
        s_villageRiver = CreateVillageRiver();
        if (s_region.heights) {
            s_regionalRiver = CreateRegionalRiver();
            s_approachModel = CreateApproachModel();
            CreateApproachGrass();
            if (s_approachModel.materialCount > 0 && s_tex[TEX_EARTH].id)
                SetMaterialTexture(&s_approachModel.materials[0], MATERIAL_MAP_DIFFUSE, s_tex[TEX_EARTH]);
        }
        if (s_terrainGrain.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);
        Image image = GenImageGradientRadial(64, 64, 0.04f, WHITE, (Color){255, 255, 255, 0});
        if (image.data) {
            s_hazePuff = LoadTextureFromImage(image);
            UnloadImage(image);
            if (s_hazePuff.id != 0) SetTextureFilter(s_hazePuff, TEXTURE_FILTER_BILINEAR);
        }
        CreateForest();
        s_dinhBanyan = BakeLandmarkTree(Grounded(2.0f, -18.8f), 1.0f, false, 831u);
        s_riverBanyan = BakeLandmarkTree(Grounded(-60.6f, -35.3f), 0.74f, false, 7251u);
        const Vector3 guava = BaiDau_GetAnchor(BAI_DAU_GUAVA);
        s_guavaTree = BakeLandmarkTree(Grounded(guava.x - 1.14f, guava.z), 1.0f, true, 2119u);
        CreateRice();
        s_riceDikes = CreateRiceDikes();
        CreateVillageStone();
        CreateVillageDebris();
        s_sky = MapProp_CreateSkyDome();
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
    s_storyLightingSet = false;
    BaiDau_SetStoryLighting(1);
    EnvShadow_SetFocus(s_focus, 38.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(DrawVillageShadowCasters, NULL);
}

void UpdateLamKinhMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    s_wake.z += dt;
    const float travel = Vector3Distance(s_focus, s_lastFocus);
    float surface;
    if (dt > 0.0f && travel > 0.08f * dt && travel < 12.0f * dt &&
        (s_wake.w == 0.0f || s_wake.z > 0.52f) &&
        GetWaterInfoLamKinhMap(s_focus.x, s_focus.z, &surface, NULL) && s_focus.y < surface + 0.12f)
        s_wake = (Vector4){s_focus.x, s_focus.z, 0.0f, Clamp(travel / (dt * 3.0f), 0.15f, 1.0f)};
    s_lastFocus = s_focus;
    if (s_lookProgress < 1.0f && dt > 0.0f) {
        s_lookProgress = fminf(1.0f, s_lookProgress + dt / 2.5f);
        s_look = StoryLook(s_phase);
        if (s_lookProgress < 1.0f)
            s_look = BlendStoryLook(s_lookFrom, s_look, Smooth(0.0f, 1.0f, s_lookProgress));
        else
            EnvShadow_InvalidateStaticCache();
        ApplyStoryLook();
    }
    MapProp_ResetNatureRenderStats();
    if (s_approachGrass.ready) MapProp_PrepareMeadow(&s_approachGrass, (Vector3){0});
    if (fabsf(s_focus.x) > 255.0f || fabsf(s_focus.z) > 235.0f) return;
    MapProp_UpdateFloraSystem(&s_flora, s_focus, dt);
    if (s_rice.ready) MapProp_PrepareMeadow(&s_rice, (Vector3){0});
}

void DrawLamKinhMap(void)
{
    if (!s_ready) return;
    const Vector3 origin = {0};
    const Color tint = s_look.light.propTint;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    // Submit opaque ground front to back. Sky depth is pinned to the far
    // plane, so covered pixels can skip the atmospheric shader.
    BeginVillageReceiver(s_villageTerrain, false);
    DrawVillageMesh(s_terrain, tint, s_villageTerrain.shader);
    if (s_villageTerrain.shader.id) EndShaderMode();
    if (s_region.tileCount) BeginVillageReceiver(s_villageRegion, false);
    for (int i = 0; i < s_region.tileCount; ++i) {
        const RegionTile *tile = &s_region.tiles[i];
        const float dx = eye.x - Clamp(eye.x, tile->minX, tile->maxX);
        const float dz = eye.z - Clamp(eye.z, tile->minZ, tile->maxZ);
        const float distanceSq = dx*dx + dz*dz;
        if (distanceSq >= 7800.0f * 7800.0f || !MapProp_IsBoxVisible(tile->bounds)) continue;
        DrawVillageMesh(tile->model, tint, s_villageRegion.shader);
    }
    if (s_region.tileCount && s_villageRegion.shader.id) EndShaderMode();
    MapProp_DrawSkyDome(&s_sky);
    BeginVillageReceiver(s_villageMesh, false);
    if (Vector3DistanceSqr(eye, (Vector3){2.0f, 4.0f, -18.8f}) < 210.0f * 210.0f)
        DrawLandmarkTree(s_dinhBanyan);
    if (Vector3DistanceSqr(eye, (Vector3){-60.6f, 4.0f, -35.3f}) < 210.0f * 210.0f)
        DrawLandmarkTree(s_riverBanyan);
    if (Vector3DistanceSqr(eye, (Vector3){-52.14f, 4.0f, -75.0f}) < 160.0f * 160.0f)
        DrawLandmarkTree(s_guavaTree);
    if (s_villageMesh.shader.id) EndShaderMode();
    if (s_region.heights) {
        DrawRegionalWater(eye);
        DrawApproach();
    } else DrawMountainSilhouette();
    if (fabsf(eye.x) <= 530.0f && fabsf(eye.z) <= 485.0f) {
        DrawRiver(eye);
        DrawRiceFields();
        s_villageReceivesShadow = true;
        for (size_t i = 0; i < sizeof(kGroups) / sizeof(kGroups[0]); ++i) {
            const VillageGroup *group = &kGroups[i];
            if (!MapProp_IsBoxVisible(group->bounds)) continue;
            BeginVillageReceiver(s_villageBatch, true);
            if (s_villageBatch.shader.id && s_villageBatch.lamp >= 0) {
                SetShaderValue(s_villageBatch.shader, s_villageBatch.lamp, &group->lamp, SHADER_UNIFORM_VEC4);
            }
            group->draw();
            if (s_villageBatch.shader.id) EndShaderMode();
        }
        s_villageReceivesShadow = false;
    }
    if (fabsf(eye.x) <= 280.0f && fabsf(eye.z) <= 260.0f) {
        MapProp_DrawRockSystem(&s_villageRocks, false);
        MapProp_DrawDebrisSystem(&s_groundDebris, eye);
        MapProp_DrawFloraSystem(&s_flora);
        if (s_rice.ready) MapProp_DrawMeadow(&s_rice, origin, s_time, s_flora.windDirection, kRiceWind);
    }
    if (s_approachGrass.ready)
        MapProp_DrawMeadow(&s_approachGrass, origin, s_time, (Vector2){0.77f, 0.41f}, 0.074f);
    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.77f, 0.41f}, 0.22f);
}

void DrawTransparentLamKinhMap(void)
{
    // The ellipsoid field is also rendered in analytical height-fog mode.
    // Keep the legacy puffs only if the medium is unavailable.
    if (s_mistCount == 8 && VolumetricFog_IsEnabled() && Fog_GetRenderMode() != FOG_MODE_OFF) return;
    if (s_look.moonOcclusion <= 0.0f || !s_cameraValid || s_hazePuff.id == 0 || Vector3LengthSqr(s_focus) > 156.0f * 156.0f) return;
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
                         (Color){178, 190, 193, (unsigned char)((38 - 2 * i) * s_look.moonOcclusion)});
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

void UnloadLamKinhMap(void)
{
    if (s_ready) {
        EnvShadow_SetMapCasterCallback(NULL, NULL);
        Environment_ResetGroundBounceTint();
        VolumetricFog_SetDistantCoverage(1.0f);
        PostFX_ClearMapProfile();
        Environment_SetSunIntensity(1.0f);
        Environment_SetCloudShadowConfig(NULL);
        VolumetricFog_SetGodRayIntensity(1.0f);
        const AtmosphereProfile restored = Environment_DeriveAtmosphere((EnvFogConfig){
            .color = {30, 30, 40, 255}, .start = 200.0f, .end = 1200.0f,
            .density = 0.001f, .enabled = false}, 1.0f);
        Environment_SetAtmosphereProfile(&restored);
        for (int i = 0; i < s_mistCount; ++i) FogVolume_Destroy(s_mistIds[i]);
        s_mistCount = 0;
    }
    if (s_ready) UnloadModel(s_terrain);
    MapProp_UnloadSkyDome(&s_sky);
    if (s_regionalRiver.meshCount > 0) UnloadModel(s_regionalRiver);
    s_regionalRiver = (Model){0};
    if (s_villageRiver.meshCount > 0) UnloadModel(s_villageRiver);
    s_villageRiver = (Model){0};
    if (s_approachModel.meshCount > 0) UnloadModel(s_approachModel);
    s_approachModel = (Model){0};
    MapProp_UnloadMeadow(&s_approachGrass);
    if (s_dinhBanyan.meshCount) UnloadModel(s_dinhBanyan);
    if (s_riverBanyan.meshCount) UnloadModel(s_riverBanyan);
    if (s_guavaTree.meshCount) UnloadModel(s_guavaTree);
    s_dinhBanyan = s_riverBanyan = s_guavaTree = (Model){0};
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    MapProp_UnloadFloraSystem(&s_flora);
    MapProp_UnloadMeadow(&s_rice);
    if (s_riceDikes.meshCount) UnloadModel(s_riceDikes);
    s_riceDikes = (Model){0};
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

