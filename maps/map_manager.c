#include "maps/map_manager.h"
#include "maps/toolkit/map_foliage_grid.h"
#include "maps/toolkit/map_props.h"
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "environment/atmosphere.h"
#include "environment/weather_system.h"
#include "environment/wind/wind_system.h"
#include "environment/volumetric/froxel_fog.h"
#include "environment/volumetric/volumetric_fog.h"
#include "post_process/post_fx.h"
#include "post_process/scene_targets.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>

#define MAX_MAPS 16

static MapDefinition s_maps[MAX_MAPS];
static MapScaleMode  s_builtScale[MAX_MAPS];
static bool          s_mapInitialized[MAX_MAPS];
static MapScaleMode  s_scaleMode = MAP_SCALE_MOBA;
static int s_mapCount = 0;
static bool s_initialized = false;
static bool MapManager_Finite3(Vector3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }
static int s_activeMapIndex = 0;
static MapBeforeSwitchFn s_beforeSwitchCb = NULL;
static MapFloraSystem *s_grassEditFlora;
static MapFoliageGrid *s_grassEditGrid;
static bool (*s_getDevTime)(float *);
static void (*s_previewDevTime)(const float *);
static bool s_devTimeOverride;
static float s_devTimeValue;
static unsigned int s_devLandscapeLayers;
static unsigned int s_devHiddenLayers;

void MapManager_SetBeforeSwitchCallback(MapBeforeSwitchFn fn) {
    s_beforeSwitchCb = fn;
}

unsigned int MapManager_GetDevLandscapeLayers(void)
{
    return s_scaleMode == MAP_SCALE_OPEN_WORLD ? s_devLandscapeLayers : 0u;
}

unsigned int MapManager_GetDevHiddenLayers(void)
{
    return s_devHiddenLayers & MapManager_GetDevLandscapeLayers();
}

void MapManager_SetDevHiddenLayers(unsigned int mask)
{
    mask &= MapManager_GetDevLandscapeLayers();
    const unsigned int changed = s_devHiddenLayers ^ mask;
    if (!changed) return;
    s_devHiddenLayers = mask;
    if (changed & (MAP_DEV_LAYER_ROCKS | MAP_DEV_LAYER_TREES |
                   MAP_DEV_LAYER_BUILDINGS | MAP_DEV_LAYER_SHADOWS))
        EnvShadow_InvalidateStaticCache();
    VolumetricFog_InvalidateTemporal();
    if (changed & MAP_DEV_LAYER_FOG) FroxelFog_InvalidateHistory();
    SceneTargets_InvalidateViewHistory();
}

void MapManager_SetDevLandscapeLayers(unsigned int mask)
{
    s_devLandscapeLayers = mask;
    const char *env = mask ? getenv("WUXING_DEV_HIDDEN_LAYERS") : NULL;
    if (env && env[0])
        s_devHiddenLayers = (unsigned int)strtoul(env, NULL, 0) & mask;
    else
        s_devHiddenLayers &= mask;
}

void MapManager_SetGrassEditSource(MapFloraSystem *flora, MapFoliageGrid *grid)
{
    s_grassEditFlora = flora;
    s_grassEditGrid = grid;
}

static const MapMeadowStyle *MapManager_GrassEditStyle(void)
{
    if (s_scaleMode != MAP_SCALE_OPEN_WORLD) return NULL;
    const MapMeadowStyle *style = MapProp_GetFloraGrassEditStyle(s_grassEditFlora);
    if (!style && s_grassEditGrid && s_grassEditGrid->initialized)
        style = &s_grassEditGrid->authoredGrassStyle;
    return style;
}

unsigned int MapManager_GetGrassEditTierMask(void)
{
    return MapProp_GetMeadowEditTierMask(MapManager_GrassEditStyle());
}

bool MapManager_GetGrassEditLimits(int tier, MapGrassEditTier *out)
{
    return MapProp_GetMeadowEditLimits(MapManager_GrassEditStyle(), tier, out);
}

bool MapManager_GetGrassEditSettings(MapGrassEditSettings *current, MapGrassEditSettings *defaults)
{
    const MapMeadowStyle *style = MapManager_GrassEditStyle();
    if (!MapProp_GetMeadowEditTierMask(style)) return false;
    if (defaults) MapProp_GetMeadowEditDefaults(style, defaults);
    if (current)
    {
        if (MapProp_GetFloraGrassEditStyle(s_grassEditFlora))
            MapProp_GetFloraGrassEditSettings(s_grassEditFlora, current);
        else
            MapFoliageGrid_GetGrassEdits(s_grassEditGrid, current);
    }
    return true;
}

bool MapManager_ApplyGrassEditSettings(const MapGrassEditSettings *settings)
{
    if (!settings || !MapManager_GetGrassEditTierMask()) return false;
    if (MapProp_GetFloraGrassEditStyle(s_grassEditFlora))
    {
        if (!MapProp_ApplyFloraGrassEdit(s_grassEditFlora, settings)) return false;
        if (s_grassEditGrid && s_grassEditGrid->initialized)
        {
            MapGrassEditSettings applied;
            MapProp_GetFloraGrassEditSettings(s_grassEditFlora, &applied);
            MapFoliageGrid_ApplyGrassEdits(s_grassEditGrid, &applied);
        }
    }
    else if (!MapFoliageGrid_ApplyGrassEdits(s_grassEditGrid, settings)) return false;
    EnvShadow_InvalidateStaticCache();
    SceneTargets_InvalidateViewHistory();
    return true;
}

static void MapManager_InvalidateDevLighting(void)
{
    EnvShadow_InvalidateStaticCache();
    VolumetricFog_InvalidateTemporal();
    SceneTargets_InvalidateViewHistory();
}

void MapManager_SetDevTimeSource(bool (*getTime)(float *), void (*previewTime)(const float *))
{
    MapManager_ResetDevTime();
    s_getDevTime = getTime;
    s_previewDevTime = previewTime;
}

bool MapManager_GetDevTime(float *outTime)
{
    if (!outTime || s_scaleMode != MAP_SCALE_OPEN_WORLD || !s_getDevTime) return false;
    if (s_devTimeOverride)
    {
        *outTime = s_devTimeValue;
        return true;
    }
    return s_getDevTime(outTime);
}

bool MapManager_SetDevTime(float normalizedTime)
{
    if (!isfinite(normalizedTime) || s_scaleMode != MAP_SCALE_OPEN_WORLD || !s_previewDevTime)
        return false;
    const float next = fminf(1.0f, fmaxf(0.0f, normalizedTime));
    if (s_devTimeOverride && s_devTimeValue == next) return true;
    s_previewDevTime(&next);
    s_devTimeValue = next;
    s_devTimeOverride = true;
    MapManager_InvalidateDevLighting();
    return true;
}

void MapManager_ResetDevTime(void)
{
    if (!s_devTimeOverride) return;
    if (s_previewDevTime) s_previewDevTime(NULL);
    s_devTimeOverride = false;
    MapManager_InvalidateDevLighting();
}

static float s_devSavedEnvironmentTime;
static EnvLightingPreset s_devSavedEnvironmentLighting;

static bool MapManager_ReadEnvironmentDevTime(float *time)
{
    *time = Environment_GetTimeOfDay();
    return true;
}

static void MapManager_PreviewEnvironmentDevTime(const float *time)
{
    if (!time)
    {
        Environment_SetTimeOfDay(s_devSavedEnvironmentTime);
        Environment_ApplyProfile(&s_devSavedEnvironmentLighting);
        return;
    }
    if (!s_devTimeOverride)
    {
        s_devSavedEnvironmentTime = Environment_GetTimeOfDay();
        s_devSavedEnvironmentLighting = (EnvLightingPreset){
            .ambientColor = Environment_GetAmbientColor(),
            .sunColor = Environment_GetSunColor(),
            .sunDirection = Environment_GetSunDirection(),
            .shadowColor = Environment_GetShadowColor(),
            .fog = Environment_GetFogConfig(),
            .atmosphere = Environment_GetAtmosphereProfile(),
        };
    }
    Environment_SetTimeOfDay(*time);
}

void MapManager_UseEnvironmentDevTime(void)
{
    MapManager_SetDevTimeSource(MapManager_ReadEnvironmentDevTime, MapManager_PreviewEnvironmentDevTime);
}

static MapSpatialMetadata s_activeMetadata = {
    .spawnPoint = {6.0f, 0.0f, 4.4f},
    .arenaCenter = {6.0f, 0.0f, 4.4f},
    .arenaRadius = 18.0f,
    .hasPlayableRect = false,
};

static void MapManager_ResetActiveMetadata(void) {
    s_activeMetadata = (MapSpatialMetadata){
        .spawnPoint = {6.0f, 0.0f, 4.4f},
        .arenaCenter = {6.0f, 0.0f, 4.4f},
        .arenaRadius = 18.0f,
        .hasPlayableRect = false,
    };
}

void MapManager_SetActiveMetadata(const MapSpatialMetadata *meta) {
    if (!meta) {
        MapManager_ResetActiveMetadata();
        return;
    }
    s_activeMetadata = *meta;
    if (!MapManager_Finite3(meta->spawnPoint)) s_activeMetadata.spawnPoint=(Vector3){6,0,4.4f};
    if (!MapManager_Finite3(meta->arenaCenter)) s_activeMetadata.arenaCenter=(Vector3){6,0,4.4f};
    if (!isfinite(meta->arenaRadius) || meta->arenaRadius<=0) s_activeMetadata.arenaRadius=18;
    if (!isfinite(meta->minX) || !isfinite(meta->maxX) || !isfinite(meta->minZ) || !isfinite(meta->maxZ) ||
        meta->minX>=meta->maxX || meta->minZ>=meta->maxZ) s_activeMetadata.hasPlayableRect=false;
}

// Virtual Trigger Zones of the ACTIVE map only — repopulated by the map's
// Init (via MapManager_SetZones), cleared on every switch/init/unload.
static MapZone s_zones[MAX_MAP_ZONES];
static int s_zoneCount = 0;
static MotionObstacleQueryFn s_motionObstacleQuery;

void MapManager_SetMotionObstacleQuery(MotionObstacleQueryFn query) {
    s_motionObstacleQuery = s_mapCount > 0 ? query : NULL;
}
int MapManager_CollectMotionObstacles(Vector3 center,float radiusM,MotionObstacle *out,int capacity) {
    if (!s_mapCount || !s_motionObstacleQuery || !out || capacity<=0 ||
        !MotionObstacle_Finite3(center) || !isfinite(radiusM) || radiusM<0) return 0;
    if (capacity>MOTION_MAX_FIELD_OBSTACLES) capacity=MOTION_MAX_FIELD_OBSTACLES;
    int n=s_motionObstacleQuery(center,radiusM,out,capacity);
    if (n<0 || n>capacity) return 0;
    int valid=0;
    for(int i=0;i<n;i++) if(MotionObstacle_IsValid(&out[i])) out[valid++]=out[i];
    return valid;
}

#include "maps/maps_generated.h"

static float MapManager_WindTerrainQuery(float worldX, float worldZ, void *userData) {
    (void)userData;
    float y;
    return MapManager_SampleBaseHeight(worldX,worldZ,NULL,&y)?y:NAN;
}

void MapManager_RebuildWindTerrain(void) {
    if (s_mapCount == 0) {
        Wind_SetTerrainHeightQuery(NULL, NULL);
        return;
    }
    if (s_maps[s_activeMapIndex].GetGroundHeight != NULL || s_maps[s_activeMapIndex].SampleGroundSurface != NULL) {
        Wind_SetTerrainHeightQuery(MapManager_WindTerrainQuery, NULL);
        Vector3 center;
        float radius = 18.0f;
        MapManager_GetActiveBounds(&center, &radius);
        Vector2 centerXZ = (Vector2){ center.x, center.z };
        Vector2 halfExtentXZ = (Vector2){ radius, radius };
        float minX,maxX,minZ,maxZ;
        if (MapManager_GetActivePlayableRect(&minX,&maxX,&minZ,&maxZ)) {
            centerXZ=(Vector2){minX*.5f+maxX*.5f,minZ*.5f+maxZ*.5f};
            halfExtentXZ=(Vector2){maxX*.5f-minX*.5f,maxZ*.5f-minZ*.5f};
        }
        Wind_RebuildTerrainGrid(centerXZ, halfExtentXZ);
    } else {
        Wind_SetTerrainHeightQuery(NULL, NULL);
    }
}

void MapManager_Init(void) {
    if (s_initialized) return;
    s_initialized = true;
    s_mapCount = 0;
    s_activeMapIndex = 0;
    s_zoneCount = 0;
    memset(s_mapInitialized,0,sizeof(s_mapInitialized));
    MapManager_ResetActiveMetadata();
    Environment_SetSunIntensity(1.0f);
    RegisterGeneratedMaps();
    if (s_mapCount > 0) {
        int selected=0;
        for (int i=0;i<s_mapCount;i++) if (strcmp(s_maps[i].name,"DEFAULT_ARENA")==0) {selected=i;break;}
        const char *pin=getenv("WUXING_MAP");
        if (pin && *pin) for (int i=0;i<s_mapCount;i++) if (strcmp(s_maps[i].name,pin)==0) {selected=i;break;}
        MapManager_SetActiveIndex(selected);
    } else MapManager_RebuildWindTerrain();
}

void MapManager_Register(const char* name, void (*init)(void), void (*update)(float), void (*draw)(void), void (*unload)(void)) {
    MapManager_RegisterEx(name, init, update, draw, unload, NULL, NULL, NULL);
}

void MapManager_RegisterEx(const char* name, void (*init)(void), void (*update)(float), void (*draw)(void),
                           void (*unload)(void), float (*getGroundHeight)(float x, float z),
                           MapGroundSurfaceSampleFn sampleGroundSurface,
                           void (*drawTransparent)(void)) {
    if (!name || !*name || s_mapCount >= MAX_MAPS) return;
    for (int i=0;i<s_mapCount;i++) if (strcmp(s_maps[i].name,name)==0) return;
    s_maps[s_mapCount++] = (MapDefinition){
        .name = name,
        .Init = init,
        .Update = update,
        .Draw = draw,
        .Unload = unload,
        .GetGroundHeight = getGroundHeight,
        .SampleGroundSurface = sampleGroundSurface,
        .DrawTransparent = drawTransparent
    };
}

void MapManager_RegisterWaterHooks(const char *name,
                                   bool (*getWaterInfo)(float x, float z, float *outSurfaceY, float *outWaterDepth),
                                   void (*setWaterInteractor)(Vector3, Vector3, float),
                                   void (*addWaterRipple)(Vector3, float, float)) {
    if (!name) return;
    for (int i = 0; i < s_mapCount; i++) {
        if (strcmp(s_maps[i].name, name) == 0) {
            s_maps[i].GetWaterInfo = getWaterInfo;
            s_maps[i].SetWaterInteractor = setWaterInteractor;
            s_maps[i].AddWaterRipple = addWaterRipple;
            return;
        }
    }
}

bool MapManager_GetWaterInfoAt(float x, float z, float *outSurfaceY, float *outWaterDepth) {
    if (s_mapCount == 0 || !isfinite(x) || !isfinite(z)) return false;
    bool (*fn)(float, float, float*, float*) = s_maps[s_activeMapIndex].GetWaterInfo;
    float y=0,depth=0;
    if (!fn || !fn(x,z,&y,&depth) || !isfinite(y) || !isfinite(depth) || depth<0) return false;
    if (outSurfaceY) *outSurfaceY=y;
    if (outWaterDepth) *outWaterDepth=depth;
    return true;
}

void MapManager_SetWaterInteractor(Vector3 position, Vector3 velocity, float radius) {
    if (s_mapCount == 0 || !MapManager_Finite3(position) || !MapManager_Finite3(velocity) || !isfinite(radius) || radius<0) return;
    float surfY = 0.0f, depth = 0.0f;
    float sub = 0.0f;
    if (MapManager_GetWaterInfoAt(position.x, position.z, &surfY, &depth) && depth > 0.01f) {
        sub = fmaxf(0.0f, fminf(1.0f, (surfY + 0.30f - position.y) / 0.65f));
    }
    MapProp_SetGlobalWaterInteractor(position, velocity, radius, sub);
    void (*fn)(Vector3, Vector3, float) = s_maps[s_activeMapIndex].SetWaterInteractor;
    if (fn) fn(position, velocity, radius);
}

void MapManager_AddWaterRipple(Vector3 position, float radius, float intensity) {
    if (s_mapCount == 0 || !MapManager_Finite3(position) || !isfinite(radius) || radius<0 || !isfinite(intensity)) return;
    MapProp_PushGlobalWaterRipple(position, radius, intensity);
    void (*fn)(Vector3, float, float) = s_maps[s_activeMapIndex].AddWaterRipple;
    if (fn) fn(position, radius, intensity);
}

void MapManager_AddWaterImpulse(Vector3 position, float radius, float ringRadius,
                                float velocity, float height, float foam, float delaySec) {
    if (s_mapCount == 0 || !MapManager_Finite3(position) || !isfinite(radius)) return;
    MapProp_ScheduleWaterImpulse(position, radius, ringRadius, velocity, height, foam, delaySec);
}

void MapManager_AddWaterImpact(Vector3 position, float radius, float power) {
    if (s_mapCount == 0 || !MapManager_Finite3(position) || !isfinite(radius) || !isfinite(power)) return;
    float k = fmaxf(0.15f, fminf(2.0f, power));
    float L = sqrtf(k);
    float r = fmaxf(0.12f, radius * sqrtf(k));
    /* Thuy-Anh 5-pulse Worthington impact sequence */
    MapProp_ScheduleWaterImpulse(position, r,         0.0f,     -1.98f * L, -0.091f * L, 0.52f * L, 0.0f);
    MapProp_ScheduleWaterImpulse(position, r * 0.49f, r * 1.24f, 1.34f * L,  0.042f * L, 0.78f * L, 0.0f);
    MapProp_ScheduleWaterImpulse(position, r * 0.74f, 0.0f,      1.58f * L,  0.053f * L, 0.67f * L, 0.14f * L);
    MapProp_ScheduleWaterImpulse(position, r * 0.48f, r * 1.83f, 0.78f * L,  0.024f * L, 0.56f,     0.115f * L);
    MapProp_ScheduleWaterImpulse(position, r * 0.43f, r * 1.62f,-0.64f * L, -0.023f * L, 0.20f,     0.35f * L);
}

void MapManager_AddWaterSlashWake(Vector3 startPos, Vector3 forward, float length,
                                  float turnRad, float duration, float power) {
    if (s_mapCount == 0 || !MapManager_Finite3(startPos) || !MapManager_Finite3(forward)) return;
    float L = fmaxf(0.28f, fminf(12.0f, length));
    float T = fmaxf(0.065f, fminf(1.2f, duration));
    float k = sqrtf(fmaxf(0.12f, fminf(1.85f, power)));
    float fl = hypotf(forward.x, forward.z);
    float fx = (fl > 1e-4f) ? (forward.x / fl) : 1.0f;
    float fz = (fl > 1e-4f) ? (forward.z / fl) : 0.0f;
    float rx = -fz;
    float rz =  fx;
    int n = (int)ceilf(L / 0.18f);
    if (n < 4) n = 4;
    if (n > 22) n = 22;

    for (int i = 0; i <= n; i++) {
        float u = (float)i / (float)n;
        /* Exact half-angle chord along straight or circular cut path */
        float halfQ = 0.5f * turnRad * u;
        float q2 = halfQ * halfQ;
        float sinc = 1.0f + q2 * (-1.0f / 6.0f + q2 * (1.0f / 120.0f - q2 / 5040.0f));
        float mid = -0.5f * turnRad + halfQ;
        float lx = cosf(mid) * (L * u * sinc);
        float lz = sinf(mid) * (L * u * sinc);
        Vector3 p = {startPos.x + fx * lx + rx * lz, startPos.y, startPos.z + fz * lx + rz * lz};
        float q = k * (0.48f + 0.52f * sinf(PI * u));
        MapProp_ScheduleWaterImpulse(p, 0.18f, 0.0f, -1.37f * q, -0.058f * q, 0.69f * q, T * u);
        if ((i & 1) == 0) {
            MapProp_ScheduleWaterImpulse(p, 0.15f, 0.0f,  1.10f * q,  0.031f * q, 0.18f,     T * u + 0.111f);
        }
    }
}

void MapManager_AddWaterWake(Vector3 position, Vector3 velocity, float power) {
    if (s_mapCount == 0 || !MapManager_Finite3(position) || !MapManager_Finite3(velocity)) return;
    float spd = hypotf(velocity.x, velocity.z);
    if (spd < 0.04f) return;
    float ang = atan2f(velocity.z, velocity.x);
    float k = fmaxf(0.18f, fminf(1.65f, power * spd * 0.24f));
    /* Real physical 3-point Mexican-hat wake injected into the 128x128 SWE heightfield */
    MapProp_ScheduleWaterImpulse(position, 0.28f, 0.0f, -1.55f * k, -0.090f * k, 0.10f, 0.0f);
    for (int s = -1; s <= 1; s += 2) {
        float dir = ang + (float)s * 1.85f;
        Vector3 sideP = {position.x + cosf(dir) * 0.24f, position.y, position.z + sinf(dir) * 0.24f};
        MapProp_ScheduleWaterImpulse(sideP, 0.20f, 0.0f, 1.00f * k, 0.045f * k, 0.07f, 0.0f);
    }
}

void MapManager_SetWaterShadowSpot(int slot, Vector3 worldPos, float radius, float opacity) {
    if (!MapManager_Finite3(worldPos) || !isfinite(radius) || !isfinite(opacity)) return;
    MapProp_SetWaterShadowSpot(slot, worldPos, radius, opacity);
}

void MapManager_RegisterCollisionHooks(const char *name,
                                       void (*resolveCollision)(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)) {
    if (!name) return;
    for (int i = 0; i < s_mapCount; i++) {
        if (strcmp(s_maps[i].name, name) == 0) {
            s_maps[i].ResolveCollision = resolveCollision;
            return;
        }
    }
}

void MapManager_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY) {
    if (s_mapCount == 0 || !pos || !MapManager_Finite3(*pos) || !isfinite(agentRadius) || agentRadius<0 || !isfinite(stepHeight)) return;
    void (*fn)(Vector3 *, float, float, float *) = s_maps[s_activeMapIndex].ResolveCollision;
    if (fn) {
        Vector3 before=*pos;
        float oldY=inOutGroundY?*inOutGroundY:0;
        fn(pos,agentRadius,stepHeight,inOutGroundY);
        if (!MapManager_Finite3(*pos) || (inOutGroundY && !isfinite(*inOutGroundY))) {
            *pos=before;if(inOutGroundY) *inOutGroundY=oldY;
        }
    }
}

#define MAP_MAX_DISPLACEMENT_HOOKS 4
static MapGroundDisplacementFn s_groundDisplacementHooks[MAP_MAX_DISPLACEMENT_HOOKS] = { NULL };
static MapGroundWaveParamsFn s_groundWaveParamsHook = NULL;

void MapManager_RegisterGroundDisplacementHook(int slotId, MapGroundDisplacementFn fn) {
    if (slotId < 0 || slotId >= MAP_MAX_DISPLACEMENT_HOOKS) return;
    s_groundDisplacementHooks[slotId] = fn;
}

void MapManager_SetGroundDisplacementHook(MapGroundDisplacementFn fn) {
    MapManager_RegisterGroundDisplacementHook(0, fn);
}

bool MapManager_HasGroundDisplacement(void) {
    for (int i = 0; i < MAP_MAX_DISPLACEMENT_HOOKS; i++)
        if (s_groundDisplacementHooks[i]) return true;
    return false;
}

static float MapManager_EvalGroundDisplacement(float x, float z) {
    float total = 0.0f;
    for (int i = 0; i < MAP_MAX_DISPLACEMENT_HOOKS; i++) {
        if (s_groundDisplacementHooks[i]) {
            float dy=s_groundDisplacementHooks[i](x,z);
            if (isfinite(dy) && isfinite(total+dy)) total+=dy;
        }
    }
    return total;
}

void MapManager_SetGroundWaveParamsHook(MapGroundWaveParamsFn fn) {
    s_groundWaveParamsHook = fn;
}

bool MapManager_GetGroundWaveParams(Vector4 *outOriginDir, Vector4 *outWaveParams, Vector4 *outWaveProfile) {
    Vector4 a={0},b={0},c={0};
    if (s_groundWaveParamsHook && s_groundWaveParamsHook(&a,&b,&c) &&
        isfinite(a.x)&&isfinite(a.y)&&isfinite(a.z)&&isfinite(a.w)&&
        isfinite(b.x)&&isfinite(b.y)&&isfinite(b.z)&&isfinite(b.w)&&
        isfinite(c.x)&&isfinite(c.y)&&isfinite(c.z)&&isfinite(c.w)) {
        if(outOriginDir) *outOriginDir=a;
        if(outWaveParams) *outWaveParams=b;
        if(outWaveProfile) *outWaveProfile=c;
        return true;
    }
    if (outOriginDir) *outOriginDir = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    if (outWaveParams) *outWaveParams = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    if (outWaveProfile) *outWaveProfile = (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    return false;
}

/* Stable, undisplaced terrain callback for physics snapshots. The flat-map
 * convention is valid only when a map is active. A failed mesh-only query is
 * missing terrain, not a fictitious zero-height cell. */
bool MapManager_SampleBaseHeight(float x,float z,void *userData,float *outHeight) {
    (void)userData;
    if (!outHeight || s_mapCount==0 || !isfinite(x) || !isfinite(z)) return false;
    const MapDefinition *m=&s_maps[s_activeMapIndex];
    float h=0;
    if (m->GetGroundHeight) h=m->GetGroundHeight(x,z);
    else if (m->SampleGroundSurface) {
        Vector3 p={x,0,z},n={0,1,0};
        if (!m->SampleGroundSurface(x,z,&p,&n)) return false;
        h=p.y;
    }
    if (!isfinite(h)) return false;
    *outHeight=h;return true;
}
static Vector3 MapManager_NormalFromSlope(float dx,float dz) {
    if (!isfinite(dx)||!isfinite(dz)) return (Vector3){0,1,0};
    float m=fmaxf(1,fmaxf(fabsf(dx),fabsf(dz)));
    Vector3 n={-dx/m,1/m,-dz/m};
    float inv=1/sqrtf(n.x*n.x+n.y*n.y+n.z*n.z);
    return (Vector3){n.x*inv,n.y*inv,n.z*inv};
}
/* Return true for a valid heightfield sample, including flat maps. Unlike
 * SampleGroundSurfaceAt, this is NOT a promise of an exact triangle receiver. */
static bool MapManager_SampleHeight(float x,float z,bool displaced,float *outHeight) {
    float h;
    if(!MapManager_SampleBaseHeight(x,z,NULL,&h)) return false;
    if(displaced) h+=MapManager_EvalGroundDisplacement(x,z);
    if(!isfinite(h)) return false;
    *outHeight=h;return true;
}
/* Use a one-sided slope at a missing cell or map edge, instead of forcing the
 * entire axis flat when just one neighbor is unavailable. */
static float MapManager_Slope(float h,float a,float b,bool hasA,bool hasB,float step) {
    double d=hasA&&hasB?((double)b-a)/(2*(double)step):hasA?((double)h-a)/step:hasB?((double)b-h)/step:0;
    return fabs(d)<=FLT_MAX?(float)d:0;
}
bool MapManager_SampleHeightfieldAt(float x,float z,float step,bool displaced,Vector3 *outPosition,Vector3 *outNormal) {
    float h;
    if (!MapManager_SampleHeight(x,z,displaced,&h)) return false;
    if(outPosition) *outPosition=(Vector3){x,h,z};
    if(outNormal) {
        const MapDefinition *m = &s_maps[s_activeMapIndex];
        if (!displaced && !m->GetGroundHeight && !m->SampleGroundSurface) {
            *outNormal = (Vector3){0,1,0};
            return true;
        }
        if(!isfinite(step)||step<=0) step=.1f;
        float a=0,b=0,c=0,d=0;
        bool ha=x-step!=x && MapManager_SampleHeight(x-step,z,displaced,&a);
        bool hb=x+step!=x && MapManager_SampleHeight(x+step,z,displaced,&b);
        bool hc=z-step!=z && MapManager_SampleHeight(x,z-step,displaced,&c);
        bool hd=z+step!=z && MapManager_SampleHeight(x,z+step,displaced,&d);
        *outNormal=MapManager_NormalFromSlope(MapManager_Slope(h,a,b,ha,hb,step),MapManager_Slope(h,c,d,hc,hd,step));
    }
    return true;
}
/* Normalize without squaring unscaled components (overflow/underflow). */
static bool MapManager_UnitSurfaceNormal(Vector3 n, Vector3 *out) {
    if (!MapManager_Finite3(n)) return false;
    float scale = fmaxf(fabsf(n.x), fmaxf(fabsf(n.y), fabsf(n.z)));
    if (!(scale > 0.0f)) return false;
    n.x /= scale; n.y /= scale; n.z /= scale;
    float inv = 1.0f / sqrtf(n.x*n.x + n.y*n.y + n.z*n.z);
    *out = (Vector3){n.x*inv, n.y*inv, n.z*inv};
    return true;
}

bool MapManager_SampleVegetationSurfaceAt(float x, float z, float normalStepM,
                                         Vector3 *outPosition, Vector3 *outNormal) {
    if (s_mapCount == 0 || !isfinite(x) || !isfinite(z)) return false;
    const MapDefinition *m = &s_maps[s_activeMapIndex];
    if (m->SampleGroundSurface) {
        Vector3 p = {x, 0, z}, n = {0, 1, 0};
        if (m->SampleGroundSurface(x, z, &p, &n) && MapManager_Finite3(p) &&
            (!outNormal || MapManager_UnitSurfaceNormal(n, &n))) {
            if (outPosition) *outPosition = p;
            if (outNormal) *outNormal = n;
            return true;
        }
        // A mesh-only map has no alternate ground receiver. Do not plant
        // vegetation on a fictitious plane or repeat a failed mesh query.
        if (!m->GetGroundHeight) return false;
    }
    // Heightfield or flat map. Never bake dynamic seismic displacement into
    // persistent vegetation roots; animate displacement in the render path.
    return MapManager_SampleHeightfieldAt(x, z, normalStepM, false,
                                         outPosition, outNormal);
}

bool MapManager_SampleGroundSurfaceAt(float x,float z,Vector3 *outPosition,Vector3 *outNormal) {
    Vector3 p={x,0,z},n={0,1,0};
    if(s_mapCount && isfinite(x) && isfinite(z)) {
        MapGroundSurfaceSampleFn fn=s_maps[s_activeMapIndex].SampleGroundSurface;
        if(fn && fn(x,z,&p,&n) && MapManager_Finite3(p) && MapManager_Finite3(n)) {
            float dy=MapManager_EvalGroundDisplacement(x,z);
            p.y+=dy;
            if(isfinite(p.y)) {
                if(outPosition) *outPosition=p;
                if(outNormal) {
                    /* Height displacement changes the slope of an upward-facing mesh. */
                    if(n.y>1e-5f && MapManager_HasGroundDisplacement()) {
                        const float e=.1f;
                        float dx=(MapManager_EvalGroundDisplacement(x+e,z)-MapManager_EvalGroundDisplacement(x-e,z))/(2*e);
                        float dz=(MapManager_EvalGroundDisplacement(x,z+e)-MapManager_EvalGroundDisplacement(x,z-e))/(2*e);
                        n=MapManager_NormalFromSlope(-n.x/n.y+dx,-n.z/n.y+dz);
                    }
                    *outNormal=n;
                }
                return true;
            }
        }
    }
    p=(Vector3){x,0,z};n=(Vector3){0,1,0};
    MapManager_SampleHeightfieldAt(x,z,.1f,true,outPosition?&p:NULL,outNormal?&n:NULL);
    if(outPosition) *outPosition=p;
    if(outNormal) *outNormal=n;
    return false; /* preserve exact-mesh legacy contract */
}
float MapManager_GetGroundHeightAt(float x,float z) {
    if (!isfinite(x)||!isfinite(z)) return 0;
    float h=0;MapManager_SampleBaseHeight(x,z,NULL,&h);
    float y=h+MapManager_EvalGroundDisplacement(x,z);
    return isfinite(y)?y:h;
}

void MapManager_Update(float dt) {
    if (s_mapCount == 0 || !isfinite(dt) || dt<0) return;
    MapProp_UpdateGlobalWaterSWE(dt);
    if (s_maps[s_activeMapIndex].Update) {
        s_maps[s_activeMapIndex].Update(dt);
    }
}

void MapManager_DrawActive(void) {
    if (s_mapCount == 0) return;
    if (s_maps[s_activeMapIndex].Draw) {
        s_maps[s_activeMapIndex].Draw();
    }
}

void MapManager_DrawTransparent(void) {
    if (s_mapCount == 0) return;
    if (s_maps[s_activeMapIndex].DrawTransparent) {
        s_maps[s_activeMapIndex].DrawTransparent();
    }
}

/* Clear transient vegetation state while the MapProp resources are still live.
 * Keep static map geometry and all cached map ownership with the map itself. */
static void MapManager_ResetVegetationInteraction(void) {
    MapProp_ClearNatureInteraction();
    MapProp_SetGrassState(MAP_GRASS_STATE_LUSH, 0.0f);
    MapProp_ClearGrassBurnZones();
}

void MapManager_Unload(void) {
    MapManager_SetDevLandscapeLayers(0);
    MapManager_SetDevTimeSource(NULL, NULL);
    MapManager_SetGrassEditSource(NULL, NULL);
    if (s_initialized && s_mapCount > 0) {
        Wind_SetTerrainHeightQuery(NULL, NULL);
        MapManager_ResetVegetationInteraction();
        MapProp_SetGroundBiomeProfile(NULL);
        MapProp_SetSnow(0.0f);
    }
    for (int i = 0; i < s_mapCount; i++) {
        if (s_mapInitialized[i] && s_maps[i].Unload) s_maps[i].Unload();
        s_mapInitialized[i] = false;
    }
    s_mapCount = 0;
    s_zoneCount = 0;
    s_motionObstacleQuery=NULL;
    s_activeMapIndex=0; s_initialized=false;
    MapManager_ResetActiveMetadata();
    memset(s_groundDisplacementHooks,0,sizeof(s_groundDisplacementHooks));
    s_groundWaveParamsHook=NULL;
    Environment_SetSunIntensity(1.0f);
    Wind_SetTerrainHeightQuery(NULL, NULL);
}

int MapManager_GetCount(void) {
    return s_mapCount;
}

const char* MapManager_GetName(int index) {
    if (index < 0 || index >= s_mapCount) return "Unknown";
    return s_maps[index].name;
}

int MapManager_GetActiveIndex(void) {
    return s_activeMapIndex;
}

void MapManager_SetActiveIndex(int index) {
    if (index >= 0 && index < s_mapCount) {
        MapManager_SetDevLandscapeLayers(0);
        MapManager_SetDevTimeSource(NULL, NULL);
        MapManager_SetGrassEditSource(NULL, NULL);
        if (s_beforeSwitchCb) s_beforeSwitchCb();
        // A wind terrain callback must not sample a map while its cached
        // terrain/vegetation resources are being destroyed or rebuilt.
        Wind_SetTerrainHeightQuery(NULL, NULL);
        s_activeMapIndex = index;
        if (s_mapInitialized[index] && s_builtScale[index] != s_scaleMode) {
            if (s_maps[index].Unload) s_maps[index].Unload();
            s_mapInitialized[index] = false;
        }
        // Clear the previous map's zones BEFORE Init so a zone-less map ends
        // up with zero zones instead of inheriting stale ones.
        s_zoneCount = 0;
        s_motionObstacleQuery=NULL;
        MapManager_ResetActiveMetadata();
        // Maps remain loaded across switches; reset opt-in direct radiance,
        // wind, weather, fog volumes, atmosphere, and biome/grass state before Init
        // so legacy maps cannot inherit another map's state.
        Environment_SetSunIntensity(1.0f);
        Environment_ResetGroundBounceTint();
        Environment_SetCloudShadowConfig(NULL);
        Environment_SetTimeOfDayPresets(NULL, NULL, 0);
        Environment_SetTimeOfDaySpeed(0.0f);
        FogVolume_ClearAll();
        VolumetricFog_SetDistantCoverage(1.0f);
        Weather_ResetImmediate();
        Wind_Reset();
        Atmosphere_Reset();
        PostFX_ClearMapProfile();
        MapProp_SetGroundBiomeProfile(NULL);
        MapProp_SetRockAridMode(0.0f);
        MapProp_SetRockVolcanicMode(0.0f);
        MapProp_SetRockAlpineMode(0.0f);
        MapProp_SetRockMetallicMode(0.0f);
        MapProp_SetCliffAridMode(0.0f);
        MapProp_SetCliffVolcanicMode(0.0f);
        MapProp_SetCliffAlpineMode(0.0f);
        MapProp_SetCliffMetallicMode(0.0f);
        MapProp_SetSnow(0.0f);
        MapProp_ClearWaterShadowSpots();
        MapProp_ClearWaterImpulses();
        MapManager_ResetVegetationInteraction();
        if (s_maps[s_activeMapIndex].Init) {
#ifdef __ANDROID__
            PollInputEvents();
#endif
            s_maps[s_activeMapIndex].Init();
            s_mapInitialized[s_activeMapIndex] = true;
            s_builtScale[s_activeMapIndex] = s_scaleMode;
#ifdef __ANDROID__
            PollInputEvents();
#endif
        }
        MapManager_RebuildWindTerrain();
    }
}

void MapManager_SetScaleMode(MapScaleMode mode) {
    if ((mode == MAP_SCALE_MOBA || mode == MAP_SCALE_OPEN_WORLD) && mode != s_scaleMode) {
        MapManager_SetDevHiddenLayers(0);
        s_scaleMode = mode;
    }
}

MapScaleMode MapManager_GetScaleMode(void) {
    return s_scaleMode;
}

float MapManager_GetWorldScaleXZ(void) {
    return (s_scaleMode == MAP_SCALE_OPEN_WORLD) ? 4.0f : 1.0f;
}

float MapManager_GetWorldScaleY(void) {
    return (s_scaleMode == MAP_SCALE_OPEN_WORLD) ? 2.2f : 1.0f;
}

Vector3 MapManager_GetActiveSpawnPoint(void) {
    if (s_mapCount == 0) return (Vector3){ 6.0f, 0.0f, 4.4f };
    Vector3 pt = s_activeMetadata.spawnPoint;
    pt.y = MapManager_GetGroundHeightAt(pt.x, pt.z);
    return pt;
}

void MapManager_GetActiveBounds(Vector3 *outCenter, float *outRadius) {
    if (s_mapCount == 0) {
        if (outCenter) *outCenter = (Vector3){ 6.0f, 0.0f, 4.4f };
        if (outRadius) *outRadius = 18.0f;
        return;
    }
    if (outCenter) *outCenter = s_activeMetadata.arenaCenter;
    if (outRadius) *outRadius = s_activeMetadata.arenaRadius;
}

bool MapManager_GetActivePlayableRect(float *minX, float *maxX, float *minZ, float *maxZ) {
    if (s_mapCount == 0 || !s_activeMetadata.hasPlayableRect) return false;
    if (minX) *minX = s_activeMetadata.minX;
    if (maxX) *maxX = s_activeMetadata.maxX;
    if (minZ) *minZ = s_activeMetadata.minZ;
    if (maxZ) *maxZ = s_activeMetadata.maxZ;
    return true;
}

void MapManager_SetZones(const MapZone *zones, int count) {
    if (zones == NULL || count <= 0) { s_zoneCount = 0; return; }
    if (count > MAX_MAP_ZONES) count = MAX_MAP_ZONES;
    s_zoneCount=0;
    for (int i=0;i<count;i++) if (MapManager_Finite3(zones[i].center) && isfinite(zones[i].radius) && zones[i].radius>=0) s_zones[s_zoneCount++]=zones[i];
}

int Map_GetZoneCount(void) {
    return s_zoneCount;
}

const MapZone *Map_GetZone(int index) {
    if (index < 0 || index >= s_zoneCount) return NULL;
    return &s_zones[index];
}

NatureZoneType Map_QueryZoneAt(Vector3 pos) {
    if(!MapManager_Finite3(pos)) return NAT_NONE;
    for (int i = 0; i < s_zoneCount; i++) {
        double dx = (double)pos.x - s_zones[i].center.x;
        double dz = (double)pos.z - s_zones[i].center.z;
        if (dx * dx + dz * dz <= (double)s_zones[i].radius * s_zones[i].radius) {
            return s_zones[i].type;
        }
    }
    return NAT_NONE;
}

void MapManager_DebugDrawZones(void) {
    for (int i = 0; i < s_zoneCount; i++) {
        Color c;
        switch (s_zones[i].type) {
            case NAT_RIVER:       c = (Color){  60, 170, 230, 255 }; break;
            case NAT_FOREST:      c = (Color){  70, 200, 110, 255 }; break;
            case NAT_DESERT_ZONE: c = (Color){ 220, 170,  70, 255 }; break;
            default:              c = (Color){ 200, 200, 200, 255 }; break;
        }
        Vector3 p = s_zones[i].center;
        p.y += 0.02f; // lift off the floor plate to avoid z-fighting
        DrawCircle3D(p, s_zones[i].radius, (Vector3){ 1, 0, 0 }, 90.0f, c);
    }
}
