#include "maps/worlds/ninh_thuan/ninh_thuan.h"
#include "assets/maps/ninh_thuan/ninh_thuan_generated_meta.h"
#include "maps/worlds/ninh_thuan/ninh_thuan_rocks_generated.h"
#include "core/gfx_quality.h"
#include "core/granular/granular_sim.h"
#include "core/resource_manager.h"
#include "environment/atmosphere.h"
#include "environment/env_shadow.h"
#include "environment/environment_system.h"
#include "environment/volumetric/volumetric_fog.h"
#include "environment/wind/wind_system.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
#include "maps/toolkit/prop_lit.h"
#include "post_process/camera_context.h"
#include "post_process/color_grade_lut.h"
#include "post_process/post_fx.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

static float s_scaleXZ = 1.0f;
static float s_scaleY = 1.0f;
static float s_mapWidth = NINH_THUAN_MAP_WIDTH;
static float s_mapDepth = NINH_THUAN_MAP_DEPTH;
static float s_heightRange = NINH_THUAN_HEIGHT_RANGE;

#define MAP_WIDTH s_mapWidth
#define MAP_DEPTH s_mapDepth
#define CLIFF_DEPTH (NINH_THUAN_CLIFF_DEPTH * s_scaleY)
#define CLOUD_SEA_Y (-5.2f * s_scaleY)
#define SHADOW_FOCUS_RADIUS 22.0f
#define SHADOW_SNAP_STEP 0.25f
#define SHADOW_HYSTERESIS_XZ 0.50f
#define SHADOW_HYSTERESIS_Y 0.50f

static Vector3 kMapCenter = {NINH_THUAN_MAP_WIDTH * 0.5f, 0.0f, NINH_THUAN_MAP_DEPTH * 0.5f};
static Vector3 s_staticShadowCenter = {-9999.0f, 0.0f, -9999.0f};
static Vector3 s_floraWindowCenter = {160.0f, 0.0f, 222.0f};

static MapDemIsland s_dem = {0};
static MapGroundSurface s_ground = {0};
static MapEcology s_habitat = {0};
static MapSkyDome s_sky = {0};
static MapWaterSurface s_coastalSea = {0};
static MapCliffSkirt s_cliff = {0};
static MapWaterSurface s_oasis = {0};
static MapRockSystem s_rocks = {0};
static MapFloraSystem s_flora = {0};
static MapTreeSystem s_trees = {0};

#define NINH_THUAN_SEA_Y -1.25f

static WindMacroConfig s_prevWindMacro = {0};
static AtmosphereMode s_prevAtmoMode = ATMO_MODE_MOONLIGHT_DUST;
static Vector3 s_lastShadowFocus = {0};
static unsigned int s_skipMask = 0;
static bool s_shadowWasEnabled = false;
static bool s_ready = false;

static MapZone s_ninhThuanZones[4];
#define NINH_THUAN_ZONE_COUNT 4

static float NinhThuanOasisBed(float x, float z, void *user)
{
    (void)user;
    return MapDem_GetGroundHeight(&s_dem, &s_ground, x, z);
}

static float NinhThuanOasisSurface(float x, float z, void *user)
{
    (void)user;
    float surfaceY = NINH_THUAN_LAKE_WATER_Y, depth = 0.0f;
    if (MapDem_GetWaterInfo(&s_dem, &s_ground, x, z, &surfaceY, &depth))
        return surfaceY;
    return NINH_THUAN_LAKE_WATER_Y;
}

static float NinhThuanCoastalBed(float x, float z, void *user)
{
    (void)user;
    if (x < 0.0f || x > MAP_WIDTH || z < 0.0f || z > MAP_DEPTH)
        return -4.8f;
    return MapDem_GetGroundHeight(&s_dem, &s_ground, x, z);
}

static float NinhThuanCoastalSurface(float x, float z, void *user)
{
    (void)x;
    (void)z;
    (void)user;
    return NINH_THUAN_SEA_Y * s_scaleY;
}

static MapDemShadowCasterCtx s_ninhThuanShadowCtx = {0};

static void DrawNinhThuanShadowCasters(Shader depthShader, void *user)
{
    (void)user;
    s_ninhThuanShadowCtx.flora = &s_flora;
    s_ninhThuanShadowCtx.rocks = &s_rocks;
    s_ninhThuanShadowCtx.ores = NULL;
    s_ninhThuanShadowCtx.trees = s_trees.ready ? &s_trees : NULL;
    s_ninhThuanShadowCtx.skipMask = s_skipMask;
    MapDem_DefaultShadowCasterCallback(depthShader, &s_ninhThuanShadowCtx);
}

static void CaptureNinhThuanStaticShadows(void)
{
    float radius = (s_scaleXZ > 1.5f) ? 140.0f : 155.0f;
    Vector3 center = (s_scaleXZ > 1.5f) ? s_staticShadowCenter : kMapCenter;
    MapDem_CaptureStaticShadows(&s_rocks, center, radius, s_skipMask);
}

static void SpawnNinhThuanDustHaze(void)
{
    FogVolume_ClearAll();
    static const LocalFogVolume kDustVolumes[] = {
        {.shape = FOG_SHAPE_CYLINDER, .position = {94.1f, 0.45f, 150.0f}, .extents = {18.0f, 0.70f, 16.0f}, .color = {242, 212, 172, 255}, .density = 0.14f, .edgeSoftness = 0.92f, .driftVelocity = {0.85f, 0.0f, 0.48f}, .active = true},
        {.shape = FOG_SHAPE_CYLINDER, .position = {NINH_THUAN_LAKE_CENTER_X, 0.45f, NINH_THUAN_LAKE_CENTER_Z}, .extents = {16.0f, 0.55f, 14.0f}, .color = {236, 228, 198, 255}, .density = 0.14f, .edgeSoftness = 0.92f, .driftVelocity = {0.60f, 0.0f, 0.35f}, .active = true},
        {.shape = FOG_SHAPE_CYLINDER, .position = {135.0f, 0.45f, 195.0f}, .extents = {16.0f, 0.65f, 16.0f}, .color = {240, 210, 168, 255}, .density = 0.12f, .edgeSoftness = 0.92f, .driftVelocity = {0.75f, 0.0f, 0.40f}, .active = true},
        {.shape = FOG_SHAPE_CYLINDER, .position = {65.0f, 0.55f, 95.0f}, .extents = {18.0f, 0.75f, 18.0f}, .color = {236, 196, 154, 255}, .density = 0.15f, .edgeSoftness = 0.92f, .driftVelocity = {0.90f, 0.0f, 0.50f}, .active = true},
    };
    for (int i = 0; i < (int)(sizeof(kDustVolumes) / sizeof(kDustVolumes[0])); i++)
    {
        LocalFogVolume v = kDustVolumes[i];
        v.position.x *= s_scaleXZ;
        v.position.z *= s_scaleXZ;
        v.position.y = MapDem_GetGroundHeight(&s_dem, &s_ground, v.position.x, v.position.z) + 0.45f * s_scaleY;
        v.extents.x *= (1.0f + 0.65f * (s_scaleXZ - 1.0f));
        v.extents.y *= s_scaleY;
        v.extents.z *= (1.0f + 0.65f * (s_scaleXZ - 1.0f));
        FogVolume_Create(&v);
    }
}

#define NINH_THUAN_MAX_GRASS 42000
#define NINH_THUAN_MAX_REEDS 320
#define NINH_THUAN_MAX_SHRUBS 520
#define NINH_THUAN_MAX_FLOWERS 760
static MapMeadowPlacement s_grassPlacements[NINH_THUAN_MAX_GRASS];
static MapMeadowPlacement s_reedPlacements[NINH_THUAN_MAX_REEDS];
static MapShrubPlacement s_shrubPlacements[NINH_THUAN_MAX_SHRUBS];
static MapFlowerPlacement s_flowerPlacements[NINH_THUAN_MAX_FLOWERS];
static int s_grassCount = 0;
static int s_reedCount = 0;
static int s_shrubCount = 0;
static int s_flowerCount = 0;

/* Static 32x32 broadphase for the original grass shelter calculation. The
 * generated map is immutable after BuildNinhThuanRocks. Candidate bitsets
 * retain ascending placement order; the original narrowphase is unchanged. */
#define NINH_ROCK_GRID 32
#define NINH_ROCK_WORDS ((NINH_THUAN_ROCK_COUNT + 32 + 31)/32)
static uint32_t s_rockShelterGrid[NINH_ROCK_GRID*NINH_ROCK_GRID][NINH_ROCK_WORDS];
static const MapRockItem *s_shelterItems;
static int s_shelterCount=-1;
static double s_shelterInvX,s_shelterInvZ;
static int NinhThuanShelterCell(double v,double inv) {
    double k=v*inv;
    if(k<=0) return 0;
    if(k>=NINH_ROCK_GRID) return NINH_ROCK_GRID-1;
    return (int)k;
}
static void BuildNinhThuanRockShelterGrid(void) {
    s_shelterCount=-1;s_shelterItems=NULL;
    if(!s_rocks.items || s_rocks.count<0 || s_rocks.count>NINH_THUAN_ROCK_COUNT+32 ||
       !(MAP_WIDTH>0) || !(MAP_DEPTH>0) || !isfinite(MAP_WIDTH) || !isfinite(MAP_DEPTH)) return;
    memset(s_rockShelterGrid,0,sizeof(s_rockShelterGrid));
    s_shelterInvX=NINH_ROCK_GRID/(double)MAP_WIDTH;
    s_shelterInvZ=NINH_ROCK_GRID/(double)MAP_DEPTH;
    for(int i=0;i<s_rocks.count;i++) {
        const MapRockItem *rk=&s_rocks.items[i];
        if(rk->archetype==MAP_ROCK_SCREE) continue;
        if(!isfinite(rk->position.x) || !isfinite(rk->position.z) ||
           !isfinite(rk->radiusScale) || rk->radiusScale<0) return;
        /* Use the same float radius as narrowphase, conservatively padded
         * by a tiny amount to cover floating-point subtraction roundoff. */
        double r=(double)(rk->radiusScale+3.4f)+.0001*(1+fabs(rk->position.x)+fabs(rk->position.z)+rk->radiusScale);
        int x0=NinhThuanShelterCell((double)rk->position.x-r,s_shelterInvX);
        int x1=NinhThuanShelterCell((double)rk->position.x+r,s_shelterInvX);
        int z0=NinhThuanShelterCell((double)rk->position.z-r,s_shelterInvZ);
        int z1=NinhThuanShelterCell((double)rk->position.z+r,s_shelterInvZ);
        for(int z=z0;z<=z1;z++) for(int x=x0;x<=x1;x++)
            s_rockShelterGrid[z*NINH_ROCK_GRID+x][i/32]|=UINT32_C(1)<<(i%32);
    }
    s_shelterItems=s_rocks.items;s_shelterCount=s_rocks.count;
}
static bool NinhThuanRockShelterOne(const MapRockItem *rk,float x,float z,float *shelter) {
    if(rk->archetype==MAP_ROCK_SCREE) return true;
    float dx=x-rk->position.x,dz=z-rk->position.z;
    float d2=dx*dx+dz*dz,maxR=rk->radiusScale+3.4f;
    if(d2<maxR*maxR) {
        float dist=sqrtf(d2)-rk->radiusScale*0.90f;
        if(dist<0.05f) return false;
        float w=fmaxf(0.0f,1.0f-dist/2.8f);
        if(w>*shelter) *shelter=w;
    }
    return true;
}
static unsigned int NinhThuanFirstBit(uint32_t bits) {
#if defined(__GNUC__) || defined(__clang__)
    return (unsigned int)__builtin_ctz(bits); /* caller guarantees nonzero */
#else
    unsigned int i=0;while(!(bits&1u)){bits>>=1;i++;}return i;
#endif
}
static bool NinhThuanRockShelter(float x,float z,float *shelter) {
    *shelter=0;
    if(!s_rocks.items) return true;
    if(s_shelterCount!=s_rocks.count || s_shelterItems!=s_rocks.items ||
       !isfinite(x) || !isfinite(z) || x<0 || z<0 || x>MAP_WIDTH || z>MAP_DEPTH) {
        for(int i=0;i<s_rocks.count;i++) if(!NinhThuanRockShelterOne(&s_rocks.items[i],x,z,shelter)) return false;
        return true;
    }
    int cx=NinhThuanShelterCell(x,s_shelterInvX),cz=NinhThuanShelterCell(z,s_shelterInvZ);
    const uint32_t *cell=s_rockShelterGrid[cz*NINH_ROCK_GRID+cx];
    int words=(s_shelterCount+31)/32;
    for(int j=0;j<words;j++) {
        uint32_t bits=cell[j];
        while(bits) {
            unsigned int i=(unsigned int)(j*32)+NinhThuanFirstBit(bits);
            bits&=bits-1;
            if(!NinhThuanRockShelterOne(&s_rocks.items[i],x,z,shelter)) return false;
        }
    }
    return true;
}

static float NinhThuanDryGrassDensity(float x, float z, void *user)
{
    (void)user;
    Vector3 groundPos, groundNormal;
    if (!MapProp_SampleGroundSurface(&s_ground, kMapCenter, x, z, &groundPos, &groundNormal))
        return 0.0f;
    if (groundNormal.y < 0.72f || groundPos.y < 0.15f)
        return 0.0f;

    float waterY = 0.0f, waterDepth = 0.0f;
    if (MapDem_GetWaterInfo(&s_dem, &s_ground, x, z, &waterY, &waterDepth))
        return 0.0f;

    // Sparse xerophytic grass tufts: clustered in sheltered rock-lee pockets & oasis fringe, leaving open dunes bare
    float oasisDist = hypotf(x - NINH_THUAN_LAKE_CENTER_X * s_scaleXZ, z - NINH_THUAN_LAKE_CENTER_Z * s_scaleXZ);
    float oasisFringe = (oasisDist < 24.0f * s_scaleXZ) ? (1.0f - fmaxf(0.0f, (oasisDist - 12.0f * s_scaleXZ) / (12.0f * s_scaleXZ))) * 0.65f : 0.0f;

    float rockShelter;
    if (!NinhThuanRockShelter(x,z,&rockShelter)) return 0.0f;

    float patch = sinf(x * 0.14f + z * 0.10f) * cosf(z * 0.17f - x * 0.12f);
    float pocket = (patch > 0.48f) ? ((patch - 0.48f) * 0.85f) : 0.0f;
    float shrubNurse = MapFlora_EvaluateShrubUnderstorey(x, z, s_shrubPlacements, s_shrubCount);
    return fminf(0.85f, rockShelter * 0.65f + oasisFringe + pocket + shrubNurse * 0.55f);
}

/* Register on both fresh load and cached map activation. Query uses the
 * runtime rock placements, including open-world scaling and stacked tors. */
static int NinhThuanMotionObstacles(Vector3 center,float radiusM,MotionObstacle *out,int capacity) {
    return s_ready ? MapProp_CollectRockMotionObstacles(&s_rocks,center,radiusM,out,capacity) : 0;
}

static void BuildNinhThuanRocks(void)
{
    s_rocks = MapProp_CreateRockSystem(
        "assets/textures/rocks/granite_diffuse.png",
        "assets/textures/rocks/granite_normal.png",
        "assets/textures/rocks/granite_roughness.png",
        NINH_THUAN_ROCK_COUNT + 32);

    float lastAnchorBaseY = 0.0f;
    float lastAnchorHScale = 1.0f;
    for (int i = 0; i < NINH_THUAN_ROCK_COUNT; i++)
    {
        const MapRockItem *item = &NINH_THUAN_ROCK_ITEMS[i];
        Vector3 pos = { item->position.x * s_scaleXZ, item->position.y * s_scaleY, item->position.z * s_scaleXZ };
        float rScale = item->radiusScale * (1.0f + 0.52f * (s_scaleXZ - 1.0f));
        float hScale = item->heightScale * (1.0f + 0.25f * (s_scaleY - 1.0f));
        Vector3 gPos = pos, gNorm = {0.0f, 1.0f, 0.0f};
        if (MapProp_SampleGroundSurface(&s_ground, kMapCenter, pos.x, pos.z, &gPos, &gNorm))
        {
            // Stacked tors/shoulders sit directly relative to their base anchor's runtime top
            // instead of scaling raw item->position.y by s_scaleY (prevents OW floating capstones).
            if (i > 0 && item->position.y > NINH_THUAN_ROCK_ITEMS[i - 1].position.y + 0.25f &&
                hypotf(item->position.x - NINH_THUAN_ROCK_ITEMS[i - 1].position.x,
                       item->position.z - NINH_THUAN_ROCK_ITEMS[i - 1].position.z) < 4.5f)
            {
                pos.y = lastAnchorBaseY + lastAnchorHScale * 0.42f - hScale * 0.14f;
            }
            else
            {
                float sink = (item->archetype == MAP_ROCK_SCREE) ? hScale * 0.18f : hScale * 0.22f;
                pos.y = gPos.y - sink;
                lastAnchorBaseY = pos.y;
                lastAnchorHScale = hScale;
            }
        }
        MapProp_AddRockItem(&s_rocks, pos, rScale, hScale, item->rotationDeg, item->archetype);
    }
}

static float NinhThuanShrubWaterClearance(float x, float z, void *ctx)
{
    (void)ctx;
    float wY = 0.0f, wD = 0.0f;
    if (MapDem_GetWaterInfo(&s_dem, &s_ground, x, z, &wY, &wD))
        return 0.0f;
    return 1.0f;
}

static float NinhThuanFlowerHeight(float x, float z, void *ctx)
{
    (void)ctx;
    return MapDem_GetGroundHeight(&s_dem, &s_ground, x, z);
}

static bool NinhThuanFlowerExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    Vector3 gp = {0}, gn = {0};
    float wy = 0.0f, wd = 0.0f;
    if (!MapDem_SampleGroundSurface(&s_dem, &s_ground, x, z, &gp, &gn))
        return true;
    if (gn.y < 0.74f || gp.y < 0.15f)
        return true;
    return MapDem_GetWaterInfo(&s_dem, &s_ground, x, z, &wy, &wd);
}

static void BuildNinhThuanFlora(void)
{
    Vector2 minB = {12.0f * s_scaleXZ, 12.0f * s_scaleXZ};
    Vector2 maxB = {MAP_WIDTH - 12.0f * s_scaleXZ, MAP_DEPTH - 12.0f * s_scaleXZ};
#ifdef __ANDROID__
    const float grassSpacing = 1.25f;
    const int   maxGrass     = 3200;
#else
    float grassSpacing = (s_scaleXZ > 1.5f) ? 0.58f : 0.62f;
    const int maxGrass = NINH_THUAN_MAX_GRASS;
#endif

    float oasisCx = NINH_THUAN_LAKE_CENTER_X * s_scaleXZ;
    float oasisCz = NINH_THUAN_LAKE_CENTER_Z * s_scaleXZ;
    int shrubBudget = (s_scaleXZ > 1.5f) ? NINH_THUAN_MAX_SHRUBS : 180;

    // 1. Xerophytic desert shrubs (Xeric Thorn, Desert Sage, Agave, Gnarled Deadwood)
    s_shrubCount = MapFlora_GenerateShrubPlacements(
        s_shrubPlacements, &s_ground, kMapCenter,
        (MapShrubDistributionConfig){
            .minBounds = minB,
            .maxBounds = maxB,
            .maxCount = shrubBudget,
            .minSpacing = 2.60f,
            .seed = 0xD35E27u,
            .aridWeight = 1.0f,
            .rocks = s_rocks.items,
            .rockCount = s_rocks.count,
            .sampleWaterClearance = NinhThuanShrubWaterClearance,
            .useStratifiedGrid = (s_scaleXZ > 1.5f),
            .focalPoints = {{s_floraWindowCenter.x, s_floraWindowCenter.z}, {oasisCx, oasisCz}},
            .focalCount = (s_scaleXZ > 1.5f) ? 2 : 0,
            .focalCoreRadius = 65.0f,
        });

    MapMeadowDistribution dist = {
        .minBounds = minB,
        .maxBounds = maxB,
        .spacing = grassSpacing,
        .jitter = 0.28f,
        .minRadius = 0.17f,
        .maxRadius = 0.28f,
        .minHeight = 0.24f,
        .maxHeight = 0.44f,
        .yOffset = 0.0f,
        .seed = 90421u,
        .focalPoints = {{s_floraWindowCenter.x, s_floraWindowCenter.z}, {oasisCx, oasisCz}},
        .focalCount = (s_scaleXZ > 1.5f) ? 2 : 0,
        .focalCoreRadius = 68.0f,
        .focalOuterRadius = 210.0f,
        .focalOuterFloor = 0.14f,
    };
    MapFlora_BeginShrubInfluenceIndex(s_shrubPlacements, s_shrubCount);
    s_grassCount = MapProp_GenerateMeadowPlacements(
        s_grassPlacements, maxGrass,
        &s_ground, kMapCenter,
        dist, NinhThuanDryGrassDensity, NULL);
    MapFlora_EndShrubInfluenceIndex();

    // Organic oasis shoreline reeds + 3D Cỏ Lau plumes hugging the true oasis water margin
    s_reedCount = 0;
    float scanR = 24.0f * s_scaleXZ;
    unsigned int rRng = 0x541923u;
    for (int a = 0; a < 420 && s_reedCount < NINH_THUAN_MAX_REEDS; a++)
    {
        rRng = rRng * 1664525u + 1013904223u;
        float u0 = (float)((rRng >> 16) & 0xFFFFu) / 65535.0f;
        rRng = rRng * 1664525u + 1013904223u;
        float u1 = (float)((rRng >> 16) & 0xFFFFu) / 65535.0f;
        float ang = u0 * (2.0f * PI);
        float rad = (6.0f + u1 * scanR);
        float rx = oasisCx + cosf(ang) * rad;
        float rz = oasisCz + sinf(ang) * rad;
        float wY = 0.0f, wD = 0.0f;
        if (MapDem_GetWaterInfo(&s_dem, &s_ground, rx, rz, &wY, &wD))
            continue;
        // Check if within ~1.6m of oasis water edge
        bool nearWater = false;
        for (int k = 0; k < 4 && !nearWater; k++)
        {
            float ka = (float)k * (PI * 0.5f);
            if (MapDem_GetWaterInfo(&s_dem, &s_ground, rx + cosf(ka) * 1.5f, rz + sinf(ka) * 1.5f, &wY, &wD))
                nearWater = true;
        }
        if (!nearWater)
            continue;
        Vector3 gp, gn;
        if (MapProp_SampleGroundSurface(&s_ground, kMapCenter, rx, rz, &gp, &gn) && gn.y > 0.72f)
        {
            s_reedPlacements[s_reedCount++] = (MapMeadowPlacement){
                .position = gp,
                .radius = 0.24f + 0.06f * u0,
                .height = 0.92f + 0.34f * u1,
                .rotationDeg = u0 * 360.0f,
                .phase = u1,
            };
        }
    }

    // 3. Desert Wildflower Colonies (Kim Sa Liên & Hoàng Thứ Hoa) around oasis & rock-lee pockets
    static MapFloraFlowerCluster s_flowerClusters[20];
    const int clusterCount = (s_scaleXZ > 1.5f) ? 20 : 10;
    const int flowersPerCluster = 38;
    if (s_scaleXZ > 1.5f)
    {
        static const int kDesertSpecies[2] = {MAP_FLOWER_SPECIES_SA_LIEN, MAP_FLOWER_SPECIES_HOANG_THU};
        MapFlora_GenerateOpenWorldFlowerClusters(
            s_flowerClusters, clusterCount, flowersPerCluster,
            (Vector2){s_floraWindowCenter.x, s_floraWindowCenter.z},
            (Vector2){oasisCx, oasisCz},
            7.5f, 24.0f, 170.0f,
            kDesertSpecies, 2, (Color){248, 194, 38, 255},
            NinhThuanFlowerHeight, NinhThuanFlowerExcluded, NULL, 0xD35F10u);
    }
    else
    {
        for (int i = 0; i < clusterCount; i++)
        {
            float ang = (float)i * (6.2831853f / (float)clusterCount) + 0.42f;
            float distR = 14.5f + (float)(i % 3) * 4.5f;
            float fx = oasisCx + cosf(ang) * distR;
            float fz = oasisCz + sinf(ang) * distR;
            float fy = MapDem_GetGroundHeight(&s_dem, &s_ground, fx, fz);
            int sp = (i % 2 == 0) ? MAP_FLOWER_SPECIES_SA_LIEN : MAP_FLOWER_SPECIES_HOANG_THU;
            s_flowerClusters[i] = (MapFloraFlowerCluster){
                .center = {fx, fy, fz},
                .radius = {3.6f, 3.2f},
                .flowerCount = flowersPerCluster,
                .primarySpecies = sp,
                .species = {(unsigned char)sp, (unsigned char)sp, MAP_FLOWER_SPECIES_HOANG_THU, MAP_FLOWER_SPECIES_SA_LIEN},
                .primaryColor = MapProp_GetFlowerSpeciesColor(sp, false),
                .accentColor = MapProp_GetFlowerSpeciesColor(sp, true),
                .discalCenterColor = {248, 194, 38, 255},
            };
        }
    }
    s_flowerCount = clusterCount * flowersPerCluster;
    MapFlora_GenerateFlowerPlacements(s_flowerPlacements, s_flowerCount, s_flowerClusters, clusterCount,
                                      NinhThuanFlowerHeight, NinhThuanFlowerExcluded, NULL, 0xD35F10u);
    s_flowerCount = MapFlora_ExcludeFlowerPlacements(s_flowerPlacements, s_flowerClusters,
                                                    clusterCount, NinhThuanFlowerExcluded, NULL);

    s_flora = MapProp_CreateFloraSystem(
        s_grassPlacements, s_grassCount,
        s_reedPlacements, s_reedCount,
        s_flowerPlacements, s_flowerClusters, clusterCount,
        (MapFloraStyle){
            .grassRootColor = {112, 82, 48, 255},
            .grassTipColor = {224, 192, 122, 255},
            .bladesPerClump = 6,
            .bladeSegments = 3,
            .bladeWidthScale = 0.132f,
            .lodDistance = 36.0f,
            .midLodDistance = 24.0f,
            .drawDistance = 120.0f,
            .shadowDistance = (s_scaleXZ > 1.5f) ? 20.0f : 24.0f,
            .grassState = MAP_GRASS_STATE_DRY,
            .dryness = 0.84f,
            .reedRootColor = {38, 62, 26, 255},
            .reedTipColor = {138, 156, 74, 255},
            .hasReedPlumes = false,
            .botanicalVariation = 1.0f,
            .enableCoLauPlumes = true,
            .coLauOnReeds = true,
            .coLauPlumeDensity = 0.88f,
            .coLauPlumeTint = {240, 224, 186, 255},
            .grassGrowthForm = MAP_MEADOW_GROWTH_XERIC_TUSSOCK,
            .shrubPlacements = s_shrubPlacements,
            .shrubCount = s_shrubCount,
            .shrubDrawDistance = 105.0f,
        });
}

void InitNinhThuanMap(void)
{
    s_scaleXZ = MapManager_GetWorldScaleXZ();
    s_scaleY  = MapManager_GetWorldScaleY();
    s_mapWidth = NINH_THUAN_MAP_WIDTH * s_scaleXZ;
    s_mapDepth = NINH_THUAN_MAP_DEPTH * s_scaleXZ;
    s_heightRange = NINH_THUAN_HEIGHT_RANGE * s_scaleY;
    kMapCenter = (Vector3){s_mapWidth * 0.5f, 0.0f, s_mapDepth * 0.5f};

    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = {160.0f * s_scaleXZ, 0.0f, 222.0f * s_scaleXZ},
        .arenaCenter = {94.15f * s_scaleXZ, 0.0f, 150.0f * s_scaleXZ},
        .arenaRadius = 135.0f * s_scaleXZ,
        .hasPlayableRect = true,
        .minX = 6.0f * s_scaleXZ, .maxX = 182.0f * s_scaleXZ,
        .minZ = 6.0f * s_scaleXZ, .maxZ = 294.0f * s_scaleXZ,
    });
    s_staticShadowCenter = kMapCenter;

    s_ninhThuanZones[0] = (MapZone){.center = {NINH_THUAN_LAKE_CENTER_X * s_scaleXZ, 0.0f, NINH_THUAN_LAKE_CENTER_Z * s_scaleXZ}, .radius = 22.0f * s_scaleXZ, .type = NAT_RIVER};
    s_ninhThuanZones[1] = (MapZone){.center = {135.0f * s_scaleXZ, 0.0f, 195.0f * s_scaleXZ}, .radius = 32.0f * s_scaleXZ, .type = NAT_DESERT_ZONE};
    s_ninhThuanZones[2] = (MapZone){.center = {94.10f * s_scaleXZ, 0.0f, 150.0f * s_scaleXZ}, .radius = 45.0f * s_scaleXZ, .type = NAT_DESERT_ZONE};
    s_ninhThuanZones[3] = (MapZone){.center = {65.0f * s_scaleXZ, 0.0f, 95.0f * s_scaleXZ}, .radius = 40.0f * s_scaleXZ, .type = NAT_DESERT_ZONE};

    s_prevWindMacro = Wind_GetMacro();
    WindMacroConfig aridWind = {
        .baseDirection = {3.85f, 0.0f, 2.15f},
        .gustAmplitude = 1.75f,
        .noiseScale = 0.065f,
        .noiseSpeed = 1.85f,
        .terrainLiftK = 1.35f,
        .heightGradientK = 0.80f,
    };
    Wind_SetMacro(&aridWind);

    s_skipMask = MapProp_GetSkipMask();
    if (!ColorGradeLut_Load("assets/maps/ninh_thuan/ninh_thuan_grade.png"))
        ColorGradeLut_UseNeutral();

    // Sun-Bleached Golden Afternoon (Ninh Thuan Coastal Semi-Arid Stone Park)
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
                .density = {.baseDensity = 0.0042f, .heightFalloff = 0.22f, .baseAltitude = -6.0f, .enableSigmoidLayer = false}
            }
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
                .density = {.baseDensity = 0.0034f, .heightFalloff = 0.20f, .baseAltitude = -6.0f, .enableSigmoidLayer = false}
            }
        },
        {
            .ambientColor = {114, 124, 144, 255},
            .sunColor = {255, 218, 166, 255},
            .sunDirection = {0.74f, -0.42f, -0.52f},
            .shadowColor = {64, 74, 108, 165},
            .fog = {.enabled = true, .color = {240, 216, 184, 255}, .start = 42.0f, .end = 235.0f, .density = 0.0028f},
            .atmosphere = {
                .color = {240, 216, 184, 255}, .start = 42.0f, .end = 235.0f, .enabled = true,
                .optics = {.rayleighLMS = {0.0088f, 0.0145f, 0.0250f}, .mieScattering = 0.0052f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 2.0f},
                .density = {.baseDensity = 0.0028f, .heightFalloff = 0.45f, .baseAltitude = -2.0f, .enableSigmoidLayer = false}
            }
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
                .density = {.baseDensity = 0.0048f, .heightFalloff = 0.22f, .baseAltitude = -6.0f, .enableSigmoidLayer = false}
            }
        },
        // 22:00 Midnight Moonlight: cool desert indigo ambient, crisp silvery lunar key light
        {
            .ambientColor = {18, 28, 58, 255},
            .sunColor = {165, 195, 250, 255},
            .sunDirection = {0.52f, -0.44f, -0.73f},
            .shadowColor = {4, 7, 18, 215},
            .fog = {.enabled = true, .color = {12, 18, 42, 255}, .start = 32.0f, .end = 215.0f, .density = 0.0062f},
            .atmosphere = {
                .color = {12, 18, 42, 255}, .start = 32.0f, .end = 215.0f, .enabled = true,
                .optics = {.rayleighLMS = {0.0042f, 0.0078f, 0.0195f}, .mieScattering = 0.0045f, .mieAnisotropy = 0.80f, .multipleScatteringAmp = 1.75f},
                .density = {.baseDensity = 0.0048f, .heightFalloff = 0.24f, .baseAltitude = -6.0f, .enableSigmoidLayer = false}
            }
        }
    };
    static const float kNinhThuanTimes[5] = {0.25f, 0.50f, 0.64f, 0.7708f, 0.92f};
    Environment_SetTimeOfDayPresets(kNinhThuanToD, kNinhThuanTimes, 5);
    Environment_SetTimeOfDay(0.64f);
    Environment_SetTimeOfDaySpeed(0.0f);
    Environment_SetAmbientColor((Color){114, 124, 144, 255});
    Environment_SetSunColor((Color){255, 218, 166, 255});
    Environment_SetSunIntensity(1.72f);
    Environment_SetSunDirection(Vector3Normalize((Vector3){0.74f, -0.42f, -0.52f}));
    Environment_SetShadowColor((Color){64, 74, 108, 165});
    if (Environment_IsNightMode())
        Environment_ApplyMoonlightNight();

    PostFXMapProfile postProfile = {
        .enabled = true,
        .exposure = 1.02f,
        .contrast = 1.10f,
        .saturation = 1.01f,
        .bloomIntensity = 0.17f,
        .shadowTint = {0.86f, 0.92f, 1.08f},
        .highlightTint = {1.08f, 0.99f, 0.89f},
        .bloomThreshold = 1.10f,
        .bloomKnee = 0.42f,
        .hueRestore = 0.62f,
    };
    if (s_skipMask & MAP_SKIP_GRADE)
        PostFX_ClearMapProfile();
    else
        PostFX_SetMapProfile(postProfile);

    AtmosphereProfile atmos = kNinhThuanToD[2].atmosphere;
    atmos.enabled = false;
    if (!Environment_IsNightMode()) Environment_SetAtmosphereProfile(&atmos);
    VolumetricFog_SetGodRayIntensity(0.95f);
    VolumetricFog_SetDistantCoverage(0.40f);
    s_prevAtmoMode = Atmosphere_GetMode();
    Atmosphere_SetMode(ATMO_MODE_DESERT_DUST);
    Atmosphere_Configure(kMapCenter, (Vector3){28.0f, 1.8f, 28.0f}, 360, (Color){248, 220, 174, 255});
    PostFX_SetHeatHaze(0.0f, 0.0f, 0.0f);
    EnvCloudShadowConfig cloudConfig = {
        .enabled = true,
        .strength = 0.22f,
        .worldSize = 160.0f,
        .planeHeight = 90.0f,
        .coverage = 0.36f,
        .softness = 0.34f,
        .windSpeedScale = 0.85f,
    };
    Environment_SetCloudShadowConfig((s_skipMask & MAP_SKIP_CLOUDSHADOW) ? NULL : &cloudConfig);
    if (s_skipMask & MAP_SKIP_FOGVOLUMES)
        FogVolume_ClearAll();
    else
        SpawnNinhThuanDustHaze();

    // Activate Earth/Arid Biome Shaders (Terrain, Rock, Cliff)
    MapGroundBiomeProfile earthBiome = {
        .aridFactor = 1.0f,
        .strataStrength = 0.50f,
        .grusColor = {0.68f, 0.56f, 0.42f},
        .hardpanColor = {0.54f, 0.41f, 0.30f},
        .lichenColor = {0.58f, 0.42f, 0.22f},
    };
    MapProp_SetGroundBiomeProfile(&earthBiome);
    MapProp_SetRockAridMode(1.0f);
    MapProp_SetCliffAridMode(1.0f);
    MapProp_SetCliffSeaLevel(NINH_THUAN_SEA_Y * s_scaleY);
    MapProp_SetGrassState(MAP_GRASS_STATE_DRY, 0.0f);
    {
        MapGrassCondition aridGrass = MapProp_GetGrassCondition();
        aridGrass.dryness = 0.88f;
        MapProp_SetGrassCondition(aridGrass);
    }

    if (s_ready)
    {
        EnvShadow_SetFocus(s_lastShadowFocus, SHADOW_FOCUS_RADIUS);
        EnvShadow_SetMapCasterCallback(DrawNinhThuanShadowCasters, NULL);
        EnvShadow_InvalidateStaticCache();
        if (s_scaleXZ > 1.5f)
    {
        float sdx = camera.target.x - s_staticShadowCenter.x;
        float sdz = camera.target.z - s_staticShadowCenter.z;
        if (sdx * sdx + sdz * sdz > 70.0f * 70.0f)
        {
            s_staticShadowCenter = camera.target;
            EnvShadow_InvalidateStaticCache();
        }
    }
    CaptureNinhThuanStaticShadows();
        MapManager_SetZones(s_ninhThuanZones, NINH_THUAN_ZONE_COUNT);
        MapManager_SetMotionObstacleQuery(NinhThuanMotionObstacles);
        return;
    }

#if !defined(__ANDROID__)
    s_shadowWasEnabled = EnvShadow_IsEnabled();
    EnvShadow_SetEnabled(true);
#endif
    s_lastShadowFocus = camera.target;
    EnvShadow_SetFocus(s_lastShadowFocus, SHADOW_FOCUS_RADIUS);

    MapDem_InitIsland(&s_dem, MAP_WIDTH, MAP_DEPTH, s_heightRange, CLIFF_DEPTH,
                      "assets/maps/ninh_thuan/ninh_thuan_ecology_splat.png",
                      "assets/maps/ninh_thuan/ninh_thuan_water_height.png");

    const char *hfPath = (s_scaleXZ > 1.5f && FileExists("assets/maps/ninh_thuan/ninh_thuan_heightfield_ow.png"))
                             ? "assets/maps/ninh_thuan/ninh_thuan_heightfield_ow.png"
                             : "assets/maps/ninh_thuan/ninh_thuan_heightfield.png";
    s_ground = MapProp_CreateGroundHeightfield16(
        hfPath, MAP_WIDTH, MAP_DEPTH,
        CLIFF_DEPTH + s_heightRange, CLIFF_DEPTH, 3.6f,
        "assets/maps/ninh_thuan/ninh_thuan_ecology_splat.png",
        "assets/textures/dirt_diffuse.png",
        "assets/textures/dirt_diffuse.png");

    MapEcology_LoadBakedAssets(&s_habitat,
                               "assets/maps/ninh_thuan/ninh_thuan_habitat.png",
                               "assets/maps/ninh_thuan/ninh_thuan_habitat_distance.png",
                               (Vector4){0, 0, MAP_WIDTH, MAP_DEPTH},
                               NULL, 0, NULL, NULL);
    MapProp_SetGroundEcology(&s_ground, &s_habitat);

    MapProp_SetGroundTint(&s_ground, (Color){204, 186, 154, 255});
    MapProp_SetGroundSurfaceMaps(&s_ground,
                                 "assets/textures/dirt_material.png",
                                 "assets/textures/dirt_material.png");
    MapProp_SetGroundReliefMap(&s_ground, "assets/maps/ninh_thuan/ninh_thuan_relief.png");
    MapProp_SetGroundDebrisMap(&s_ground, "assets/maps/ninh_thuan/ninh_thuan_debris_map.png");
    MapProp_SetGroundRockMaps(&s_ground,
                              "assets/textures/rocks/granite_diffuse.png",
                              "assets/textures/rocks/granite_normal.png");

    s_sky = MapProp_CreateSkyDome();
    if (!(s_skipMask & MAP_SKIP_CLIFF))
        s_cliff = MapProp_CreateCliffSkirt(&s_ground, kMapCenter, -0.45f * s_scaleY, -26.0f * s_scaleY);

    const float seaY = NINH_THUAN_SEA_Y * s_scaleY;
    const float seaSpan = (s_scaleXZ > 1.5f) ? (620.0f * s_scaleXZ) : 840.0f;
    const int seaSegs = (s_scaleXZ > 1.5f) ? 84 : 72;
    s_coastalSea = MapProp_CreateWaterPatch(
        (Vector3){kMapCenter.x, seaY, kMapCenter.z},
        seaSpan, seaSpan,
        (MapWaterConfig){
            .ecosystem = WATER_ECO_CUSTOM,
            .segments = seaSegs,
            .rings = seaSegs,
            .waveHeight = 0.28f,
            .waveScale = 0.45f,
            .waveSpeed = 1.20f,
            .flowVelocity = {0.20f, 0.14f},
            .detailScale = 0.24f,
            .detailStrength = 0.42f,
            .maxDepth = 4.2f,
            .absorption = {0.58f, 0.15f, 0.06f},
            .scatterColor = {0.06f, 0.52f, 0.50f},
            .scatterCoeff = 0.48f,
            .causticsStrength = 0.42f,
            .causticsScale = 1.45f,
            .foamThreshold = 0.28f,
            .deepColor = {6, 44, 74, 255},
            .shallowColor = {26, 158, 152, 235},
            .foamColor = {250, 248, 242, 235},
        });
    MapProp_BuildOceanShoreField(&s_coastalSea, &s_ground, &s_cliff, kMapCenter,
                                MAP_WIDTH, MAP_DEPTH, seaY, seaSpan);
    MapProp_SetWaterTerrainSource(&s_coastalSea, NinhThuanCoastalBed, NinhThuanCoastalSurface, NULL);

    s_oasis = MapProp_CreateTerrainWater("assets/maps/ninh_thuan/ninh_thuan_water.obj",
                                         (MapWaterConfig){
                                             .ecosystem = WATER_ECO_CUSTOM,
                                             .center = {NINH_THUAN_LAKE_CENTER_X * s_scaleXZ, 0.0f, NINH_THUAN_LAKE_CENTER_Z * s_scaleXZ},
                                             .radiusX = NINH_THUAN_LAKE_RADIUS_X * s_scaleXZ,
                                             .radiusZ = NINH_THUAN_LAKE_RADIUS_Z * s_scaleXZ,
                                             .waveHeight = 0.008f,
                                             .waveScale = 1.15f,
                                             .waveSpeed = 0.45f,
                                             .flowVelocity = {0.06f, 0.08f},
                                             .detailScale = 0.18f,
                                             .detailStrength = 0.10f,
                                             .maxDepth = 1.65f,
                                             .absorption = {0.50f, 0.14f, 0.08f},
                                             .scatterColor = {0.10f, 0.42f, 0.36f},
                                             .scatterCoeff = 0.30f,
                                             .causticsStrength = 0.42f,
                                             .causticsScale = 2.20f,
                                             .foamThreshold = 0.085f,
                                             .deepColor = {10, 38, 42, 236},
                                             .shallowColor = {42, 102, 88, 96},
                                             .foamColor = {245, 240, 224, 200},
                                         });
    if (s_oasis.ready && (s_scaleXZ != 1.0f || s_scaleY != 1.0f))
    {
        s_oasis.waterModel.transform = MatrixScale(s_scaleXZ, s_scaleY, s_scaleXZ);
        s_oasis.boundsCenter = (Vector3){
            s_oasis.boundsCenter.x * s_scaleXZ,
            s_oasis.boundsCenter.y * s_scaleY,
            s_oasis.boundsCenter.z * s_scaleXZ
        };
        s_oasis.boundsRadius *= s_scaleXZ;
    }
    MapProp_SetWaterTerrainSource(&s_oasis, NinhThuanOasisBed, NinhThuanOasisSurface, NULL);

    BuildNinhThuanRocks();
    BuildNinhThuanRockShelterGrid();
    s_floraWindowCenter = (s_scaleXZ > 1.5f)
                              ? (Vector3){160.0f * s_scaleXZ, 0.0f, 222.0f * s_scaleXZ}
                              : kMapCenter;
    BuildNinhThuanFlora();

    // Arid Acacia & sun-bleached dry deadwood trees across desert ridges and oasis perimeter
    {
        enum { NINH_THUAN_MAX_TREES = 44 };
        static MapTreePlacement s_ntTrees[NINH_THUAN_MAX_TREES];
        int treeCount = 0;
        unsigned int trng = 0x91E43Bu;
        float spX = 160.0f * s_scaleXZ;
        float spZ = 222.0f * s_scaleXZ;
        float minX = 18.0f * s_scaleXZ;
        float maxX = MAP_WIDTH - 18.0f * s_scaleXZ;
        float minZ = 18.0f * s_scaleXZ;
        float maxZ = MAP_DEPTH - 18.0f * s_scaleXZ;

        for (int attempt = 0; attempt < 640 && treeCount < NINH_THUAN_MAX_TREES; attempt++)
        {
            trng = trng * 1664525u + 1013904223u;
            float u0 = (float)((trng >> 16) & 0xFFFFu) / 65535.0f;
            trng = trng * 1664525u + 1013904223u;
            float u1 = (float)((trng >> 16) & 0xFFFFu) / 65535.0f;
            trng = trng * 1664525u + 1013904223u;
            float u2 = (float)((trng >> 16) & 0xFFFFu) / 65535.0f;

            float tx = minX + u0 * (maxX - minX);
            float tz = minZ + u1 * (maxZ - minZ);
            float dxA = tx - spX, dzA = tz - spZ;
            if (dxA * dxA + dzA * dzA < (15.0f * s_scaleXZ) * (15.0f * s_scaleXZ))
                continue;

            Vector3 gp = {0}, gn = {0};
            if (!MapProp_SampleGroundSurface(&s_ground, kMapCenter, tx, tz, &gp, &gn))
                continue;
            if (gp.y < seaY + 1.2f || gn.y < 0.80f)
                continue;

            float wY = 0.0f, wD = 0.0f;
            if (MapDem_GetWaterInfo(&s_dem, &s_ground, tx, tz, &wY, &wD))
                continue;

            bool blocked = false;
            for (int j = 0; j < treeCount && !blocked; j++)
            {
                float ddx = tx - s_ntTrees[j].position.x;
                float ddz = tz - s_ntTrees[j].position.z;
                if (ddx * ddx + ddz * ddz < 9.5f * 9.5f)
                    blocked = true;
            }
            for (int r = 0; r < s_rocks.count && !blocked; r++)
            {
                float ddx = tx - s_rocks.items[r].position.x;
                float ddz = tz - s_rocks.items[r].position.z;
                float clearR = s_rocks.items[r].radiusScale + 1.6f;
                if (ddx * ddx + ddz * ddz < clearR * clearR)
                    blocked = true;
            }
            if (blocked)
                continue;

            bool isDeadSnag = (u2 > 0.72f);
            MapTreeArchetype arch = isDeadSnag
                ? ((u0 > 0.5f) ? MAP_TREE_ANCIENT_PINE : MAP_TREE_MEADOW_OAK)
                : MAP_TREE_ARID_ACACIA;
            float dryness = isDeadSnag ? (0.94f + u1 * 0.06f) : (0.28f + u2 * 0.52f);
            s_ntTrees[treeCount++] = (MapTreePlacement){
                .position = {tx, 0.0f, tz},
                .scaleXZ = 0.90f + u0 * 0.42f,
                .scaleY = 0.88f + u1 * 0.36f,
                .rotationDeg = u2 * 360.0f,
                .phase = u1,
                .canopyTint = {234, 224, 186, 255},
                .archetype = arch,
                .dryness = dryness,
                .scorch = 0.0f,
            };
        }
        s_trees = MapProp_CreateTreeSystem(s_ntTrees, treeCount, &s_ground, kMapCenter, fminf(150.0f * s_scaleXZ, 210.0f));
    }

    // Seed interactive arid granular debris bed (warm loess & gravel only, no black twig specks)
#ifndef __ANDROID__
    {
        enum { NINH_THUAN_BED_CAP = 1200 };
        GranularGrainState *bedGrains = (GranularGrainState *)MemAlloc((size_t)NINH_THUAN_BED_CAP * sizeof(GranularGrainState));
        if (bedGrains)
        {
            static const uint32_t kAridMats[2] = {
                GRANULAR_MAT_LOESS_SOIL,
                GRANULAR_MAT_COARSE_GRAVEL
            };
            float bedMinX = (s_scaleXZ > 1.5f) ? fmaxf(22.0f, s_floraWindowCenter.x - 110.0f) : 22.0f;
            float bedMaxX = (s_scaleXZ > 1.5f) ? fminf(MAP_WIDTH - 22.0f, s_floraWindowCenter.x + 110.0f) : (MAP_WIDTH - 22.0f);
            float bedMinZ = (s_scaleXZ > 1.5f) ? fmaxf(22.0f, s_floraWindowCenter.z - 110.0f) : 22.0f;
            float bedMaxZ = (s_scaleXZ > 1.5f) ? fminf(MAP_DEPTH - 22.0f, s_floraWindowCenter.z + 110.0f) : (MAP_DEPTH - 22.0f);
            int count = 0;
            for (int i = 0; i < NINH_THUAN_BED_CAP * 2 && count < NINH_THUAN_BED_CAP; i++)
            {
                unsigned int h = (unsigned int)i * 747796405u + 2891336453u;
                float u0 = (float)((h ^ (h >> 15)) & 0xFFFFu) / 65536.0f;
                float u1 = (float)(((h * 1664525u + 1013904223u) >> 16) & 0xFFFFu) / 65536.0f;
                float u2 = (float)(((h * 22695477u + 1u) >> 16) & 0xFFFFu) / 65536.0f;
                float wx = bedMinX + u0 * (bedMaxX - bedMinX);
                float wz = bedMinZ + u1 * (bedMaxZ - bedMinZ);
                Vector3 gPos = {0}, gNorm = {0};
                if (MapProp_SampleGroundSurface(&s_ground, kMapCenter, wx, wz, &gPos, &gNorm) &&
                    gNorm.y >= 0.72f && gPos.y > seaY + 0.25f)
                {
                    gPos.y += 0.012f;
                    bedGrains[count++] = (GranularGrainState){
                        .position = gPos,
                        .velocity = {0.0f, 0.0f, 0.0f},
                        .radius = 0.018f + 0.010f * u2,
                        .lifetime = 999.0f,
                        .seed = u2,
                        .materialId = kAridMats[(int)(u2 * 2.0f) & 1]
                    };
                }
            }
            GranularSim_SeedMapBedFromGrains(bedGrains, count);
            MemFree(bedGrains);
        }
    }
#endif

    s_ready = true;
    MapManager_SetMotionObstacleQuery(NinhThuanMotionObstacles);
    EnvShadow_SetMapCasterCallback(DrawNinhThuanShadowCasters, NULL);
    EnvShadow_InvalidateStaticCache();
    if (s_scaleXZ > 1.5f)
    {
        s_staticShadowCenter = s_floraWindowCenter;
        EnvShadow_InvalidateStaticCache();
    }
    CaptureNinhThuanStaticShadows();
    MapManager_SetZones(s_ninhThuanZones, NINH_THUAN_ZONE_COUNT);
    MapManager_RegisterCollisionHooks("NINH_THUAN", ResolveCollisionNinhThuanMap);
}

void DrawNinhThuanMap(void)
{
    if (!s_ready)
        return;
    MapProp_ResetNatureRenderStats();

    if (!(s_skipMask & MAP_SKIP_ROCKS))
        MapProp_DrawRockSystem(&s_rocks, false);
    if (!(s_skipMask & MAP_SKIP_GROUND))
        MapProp_DrawGround(&s_ground, kMapCenter);
    if (!(s_skipMask & MAP_SKIP_CLIFF))
        MapProp_DrawCliffSkirt(&s_cliff, camera);
    if (!(s_skipMask & MAP_SKIP_FLORA))
        MapProp_DrawFloraSystem(&s_flora);
    if (s_trees.ready)
        MapProp_DrawTreeSystem(&s_trees, s_flora.time, s_flora.windDirection, s_flora.windStrength);

    /* s_coastalSea sits over s_cliff / deep abyss, so DrawWaterBed is redundant here */
    if (!(s_skipMask & MAP_SKIP_SKY))
        MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentNinhThuanMap(void)
{
    if (!s_ready)
        return;
    if (!(s_skipMask & MAP_SKIP_WATER))
    {
        float t = (float)fmod(MapProp_GetRenderTime(), 3600.0);
        MapProp_DrawWaterOverlay(&s_coastalSea, t);
        MapProp_DrawWaterOverlay(&s_oasis, t);
    }
}

void UpdateNinhThuanMap(float dt)
{
    if (!s_ready)
        return;

    MapProp_UpdateFloraSystem(&s_flora, camera.target, dt);
    if (s_trees.ready)
        MapProp_PrepareTreeSystem(&s_trees, camera);
    MapProp_UpdateWaterSurface(&s_coastalSea, dt);
    MapProp_UpdateWaterSurface(&s_oasis, dt);
    if (!(s_skipMask & MAP_SKIP_WATER))
    {
        MapProp_PrepareWaterSurface(&s_coastalSea);
        MapProp_PrepareWaterSurface(&s_oasis);
    }

    MapDem_UpdateShadowFocusAndStaticCache(
        camera.target, &s_lastShadowFocus, &s_staticShadowCenter,
        SHADOW_FOCUS_RADIUS, SHADOW_SNAP_STEP, SHADOW_HYSTERESIS_XZ, SHADOW_HYSTERESIS_Y,
        s_scaleXZ, kMapCenter, (s_scaleXZ > 1.5f) ? 140.0f : 155.0f, &s_rocks, s_skipMask);
}

void UnloadNinhThuanMap(void)
{
    Wind_SetMacro(&s_prevWindMacro);
    Atmosphere_SetMode(s_prevAtmoMode);
    ColorGradeLut_UseNeutral();
    PostFX_ClearMapProfile();
    PostFX_SetHeatHaze(0.0f, 0.0f, 0.0f);
    Environment_SetSunIntensity(1.0f);
    MapProp_SetGroundBiomeProfile(NULL);
    MapProp_SetRockAridMode(0.0f);
    MapProp_SetCliffAridMode(0.0f);

    if (!s_ready)
        return;

    EnvShadow_SetMapCasterCallback(NULL, NULL);
    EnvShadow_InvalidateStaticCache();
    EnvCloudShadowConfig cloudConfig = {
        .enabled = true,
        .strength = 0.22f,
        .worldSize = 160.0f,
        .planeHeight = 90.0f,
        .coverage = 0.36f,
        .softness = 0.34f,
        .windSpeedScale = 0.85f,
    };
    Environment_SetCloudShadowConfig((s_skipMask & MAP_SKIP_CLOUDSHADOW) ? NULL : &cloudConfig);
    VolumetricFog_SetDistantCoverage(1.0f);
    FogVolume_ClearAll();

    MapProp_ClearNatureInteraction();
    MapProp_SetGroundEcology(&s_ground, NULL);

    MapProp_UnloadWaterSurface(&s_oasis);
    MapProp_UnloadWaterSurface(&s_coastalSea);
    MapProp_UnloadFloraSystem(&s_flora);
    MapProp_UnloadTreeSystem(&s_trees);
    GranularSim_ClearMapBed();
    s_shelterCount=-1;s_shelterItems=NULL;
    MapProp_UnloadRockSystem(&s_rocks);
    if (s_cliff.ready)
        MapProp_UnloadCliffSkirt(&s_cliff);
    MapProp_UnloadSkyDome(&s_sky);
    MapProp_UnloadGround(&s_ground);

    MapDem_UnloadIsland(&s_dem);
    if (s_habitat.distanceTexture.id > 0)
        UnloadTexture(s_habitat.distanceTexture);
    s_habitat = (MapEcology){0};

#if !defined(__ANDROID__)
    EnvShadow_SetEnabled(s_shadowWasEnabled);
#endif
    s_ready = false;
}

float GetGroundHeightNinhThuanMap(float x, float z)
{
    if (!s_ready)
        return 0.0f;
    return MapDem_GetGroundHeight(&s_dem, &s_ground, x, z);
}

bool SampleGroundSurfaceNinhThuanMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    if (!s_ready)
        return false;
    return MapDem_SampleGroundSurface(&s_dem, &s_ground, x, z, outPosition, outNormal);
}

bool GetWaterInfoNinhThuanMap(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    if (!s_ready)
        return false;
    return MapDem_GetWaterInfo(&s_dem, &s_ground, x, z, outSurfaceY, outWaterDepth);
}

void SetWaterInteractorNinhThuanMap(Vector3 position, Vector3 velocity, float radius)
{
    if (!s_ready)
        return;
    MapDem_SetWaterInteractor(&s_dem, &s_ground, &s_oasis, position, velocity, radius);
}

void AddWaterRippleNinhThuanMap(Vector3 position, float radius, float intensity)
{
    if (!s_ready)
        return;
    MapProp_AddWaterRipple(&s_oasis, position, radius, intensity);
}

void SetRainNinhThuanMap(float intensity)
{
    (void)intensity;
}

void ResolveCollisionNinhThuanMap(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!s_ready)
        return;
    MapProp_ResolveRockSystemCollision(&s_rocks, pos, agentRadius, stepHeight, inOutGroundY);
    if (s_trees.ready && pos)
        *pos = MapProp_ResolveTreeSystemCollision(&s_trees, *pos, agentRadius);
}

