#ifndef MAP_WORLD_STREAM_H
#define MAP_WORLD_STREAM_H

#include "raylib.h"
#include "maps/toolkit/map_props.h"

#include <stdbool.h>

#define MAP_WORLD_STREAM_MAX_ZONES 32

typedef enum {
    MAP_ZONE_UNLOADED = 0,
    MAP_ZONE_ACTIVE   = 1,
} MapZoneState;

typedef struct MapWorldZoneVTable {
    // Always available (pure spatial/math queries, safe even when UNLOADED):
    float (*shapeHeight)(float x, float z, float demY, void *user);
    bool  (*getWaterInfo)(float x, float z, float *outSurfaceY, float *outWaterDepth, void *user);
    bool  (*isFoliageExcluded)(float x, float z, void *user);

    // Hysteresis streaming lifecycle:
    bool  (*load)(void *user);
    void  (*unload)(void *user);

    // Active-only per-frame hooks:
    void  (*update)(float dt, Vector3 focus, void *user);
    void  (*prepareFrame)(Camera3D camera, const MapLightingController *lighting, void *user);
    void  (*drawOpaque)(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user);
    void  (*drawTransparent)(Vector3 eye, void *user);
    void  (*drawCasters)(Shader depth, bool staticPass, Matrix lightVP, void *user);
    void  (*resolveCollision)(Vector3 *pos, float agentRadius, float stepHeight,
                              float *inOutGroundY, void *user);

    // Optional distant HLOD/proxy drawn when UNLOADED and within proxyRadius:
    void  (*drawProxy)(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user);
} MapWorldZoneVTable;

typedef struct {
    const char *id;
    float minX, minZ, maxX, maxZ;
    float loadRadius;
    float unloadRadius;
    float proxyRadius;
    bool  alwaysResident;
    MapRegionPatch *terrainPatch;   // optional high-res terrain inset owned by zone
    MapWorldZoneVTable vtable;
    void *user;
} MapWorldZoneDesc;

typedef struct {
    MapWorldZoneDesc desc;
    MapZoneState state;
    bool registered;
} MapWorldZoneSlot;

typedef struct {
    MapWorldZoneSlot zones[MAP_WORLD_STREAM_MAX_ZONES];
    int zoneCount;
    bool hasStaticShadowCenter;
    Vector3 staticShadowCenter;
    float staticShadowRadius;
} MapWorldStream;

void MapWorldStream_Init(MapWorldStream *stream);
void MapWorldStream_Unload(MapWorldStream *stream);

int  MapWorldStream_RegisterZone(MapWorldStream *stream, const MapWorldZoneDesc *desc);
int  MapWorldStream_FindZone(const MapWorldStream *stream, const char *id);
bool MapWorldStream_IsZoneActive(const MapWorldStream *stream, int index);
int  MapWorldStream_GetActiveCount(const MapWorldStream *stream);

// Evaluates hysteresis load/unload around `eye`. `maxLoadsPerFrame <= 0` means unlimited.
void MapWorldStream_UpdateStreaming(MapWorldStream *stream, Vector3 eye, int maxLoadsPerFrame);

// Spatial queries across registered zones:
float MapWorldStream_ShapeHeight(const MapWorldStream *stream, float x, float z, float demY);
bool  MapWorldStream_GetWaterInfo(const MapWorldStream *stream, float x, float z,
                                  float *outSurfaceY, float *outWaterDepth);
bool  MapWorldStream_IsFoliageExcluded(const MapWorldStream *stream, float x, float z);
bool  MapWorldStream_IsInsideAnyPatch(const MapWorldStream *stream, float x, float z);
bool  MapWorldStream_SamplePatchSurface(const MapWorldStream *stream,
                                        float (*heightFn)(float x, float z, void *ctx), void *ctx,
                                        float x, float z, Vector3 *outPosition, Vector3 *outNormal);

// Per-frame dispatch to active zones (and proxy/patch draws):
void MapWorldStream_Update(MapWorldStream *stream, float dt, Vector3 focus);
void MapWorldStream_PrepareFrame(MapWorldStream *stream, Camera3D camera,
                                 const MapLightingController *lighting);
void MapWorldStream_DrawTerrainPatches(const MapWorldStream *stream, Vector3 eye,
                                       float maxDrawDistance, Color tint,
                                       Shader shader, Texture2D diffuseOverride);
void MapWorldStream_DrawOpaque(const MapWorldStream *stream, Vector3 eye,
                               const MapSurfaceLightingState *surfaceState);
void MapWorldStream_DrawTransparent(const MapWorldStream *stream, Vector3 eye);
void MapWorldStream_DrawCasters(const MapWorldStream *stream, Shader depth,
                                bool staticPass, Matrix lightVP);
void MapWorldStream_ResolveCollision(const MapWorldStream *stream, Vector3 *pos,
                                     float agentRadius, float stepHeight, float *inOutGroundY);

// Dynamic static-shadow recentering across large open worlds:
typedef void (*MapWorldStaticCasterFn)(Shader depth, bool staticPass, void *user);
void MapWorldStream_UpdateStaticShadow(MapWorldStream *stream, Vector3 focus,
                                       Vector3 defaultCenter, float defaultRadius,
                                       float recenterThreshold,
                                       MapWorldStaticCasterFn drawCasters, void *user);

#endif // MAP_WORLD_STREAM_H
