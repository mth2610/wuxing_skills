#include "maps/toolkit/map_world_stream.h"

#include "environment/env_shadow.h"
#include "raymath.h"

#include <math.h>
#include <string.h>

static float ZoneDistanceToPointXZ(const MapWorldZoneDesc *d, Vector3 p)
{
    const float dx = p.x - Clamp(p.x, d->minX, d->maxX);
    const float dz = p.z - Clamp(p.z, d->minZ, d->maxZ);
    return hypotf(dx, dz);
}

static bool PointInsideZoneXZ(const MapWorldZoneDesc *d, float x, float z)
{
    return x >= d->minX && x <= d->maxX && z >= d->minZ && z <= d->maxZ;
}

void MapWorldStream_Init(MapWorldStream *stream)
{
    if (!stream) return;
    memset(stream, 0, sizeof(*stream));
}

void MapWorldStream_Unload(MapWorldStream *stream)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered) continue;
        if (slot->state == MAP_ZONE_ACTIVE && slot->desc.vtable.unload) {
            slot->desc.vtable.unload(slot->desc.user);
        }
        if (slot->desc.terrainPatch) {
            MapProp_UnloadRegionPatch(slot->desc.terrainPatch);
        }
        slot->state = MAP_ZONE_UNLOADED;
        slot->registered = false;
    }
    memset(stream, 0, sizeof(*stream));
}

int MapWorldStream_RegisterZone(MapWorldStream *stream, const MapWorldZoneDesc *desc)
{
    if (!stream || !desc || !desc->id || !desc->id[0]) return -1;
    if (stream->zoneCount >= MAP_WORLD_STREAM_MAX_ZONES) return -1;

    const int idx = stream->zoneCount++;
    MapWorldZoneSlot *slot = &stream->zones[idx];
    slot->desc = *desc;
    if (!slot->desc.alwaysResident && slot->desc.unloadRadius < slot->desc.loadRadius + 40.0f) {
        slot->desc.unloadRadius = slot->desc.loadRadius + 40.0f;
    }
    slot->state = MAP_ZONE_UNLOADED;
    slot->registered = true;
    return idx;
}

int MapWorldStream_FindZone(const MapWorldStream *stream, const char *id)
{
    if (!stream || !id) return -1;
    for (int i = 0; i < stream->zoneCount; ++i) {
        if (stream->zones[i].registered && strcmp(stream->zones[i].desc.id, id) == 0)
            return i;
    }
    return -1;
}

bool MapWorldStream_IsZoneActive(const MapWorldStream *stream, int index)
{
    if (!stream || index < 0 || index >= stream->zoneCount) return false;
    return stream->zones[index].registered && stream->zones[index].state == MAP_ZONE_ACTIVE;
}

int MapWorldStream_GetActiveCount(const MapWorldStream *stream)
{
    if (!stream) return 0;
    int count = 0;
    for (int i = 0; i < stream->zoneCount; ++i) {
        if (stream->zones[i].registered && stream->zones[i].state == MAP_ZONE_ACTIVE) count++;
    }
    return count;
}

void MapWorldStream_UpdateStreaming(MapWorldStream *stream, Vector3 eye, int maxLoadsPerFrame)
{
    if (!stream) return;
    int loadsThisFrame = 0;

    // 1. Unload distant non-resident zones first to free VRAM before loading new ones.
    for (int i = 0; i < stream->zoneCount; ++i) {
        MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state != MAP_ZONE_ACTIVE || slot->desc.alwaysResident)
            continue;
        const float dist = ZoneDistanceToPointXZ(&slot->desc, eye);
        if (dist > slot->desc.unloadRadius) {
            if (slot->desc.vtable.unload) slot->desc.vtable.unload(slot->desc.user);
            if (slot->desc.terrainPatch) MapProp_UnloadRegionPatchHighRes(slot->desc.terrainPatch);
            slot->state = MAP_ZONE_UNLOADED;
            TraceLog(LOG_INFO, "WORLD_STREAM: UNLOAD zone=%s dist=%.1fm", slot->desc.id, dist);
        }
    }

    // 2. Load zones entering loadRadius (or alwaysResident).
    for (int i = 0; i < stream->zoneCount; ++i) {
        MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state == MAP_ZONE_ACTIVE) continue;
        const float dist = ZoneDistanceToPointXZ(&slot->desc, eye);
        if (!slot->desc.alwaysResident && dist > slot->desc.loadRadius) continue;
        if (maxLoadsPerFrame > 0 && loadsThisFrame >= maxLoadsPerFrame) break;

        bool ok = true;
        if (slot->desc.vtable.load) ok = slot->desc.vtable.load(slot->desc.user);
        if (ok) {
            slot->state = MAP_ZONE_ACTIVE;
            loadsThisFrame++;
            TraceLog(LOG_INFO, "WORLD_STREAM: LOAD zone=%s dist=%.1fm", slot->desc.id, dist);
        }
    }
}

float MapWorldStream_ShapeHeight(const MapWorldStream *stream, float x, float z, float demY)
{
    if (!stream) return demY;
    float y = demY;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || !slot->desc.vtable.shapeHeight) continue;
        if (PointInsideZoneXZ(&slot->desc, x, z)) {
            y = slot->desc.vtable.shapeHeight(x, z, y, slot->desc.user);
        }
    }
    return y;
}

bool MapWorldStream_GetWaterInfo(const MapWorldStream *stream, float x, float z,
                                 float *outSurfaceY, float *outWaterDepth)
{
    if (!stream) return false;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || !slot->desc.vtable.getWaterInfo) continue;
        if (PointInsideZoneXZ(&slot->desc, x, z) &&
            slot->desc.vtable.getWaterInfo(x, z, outSurfaceY, outWaterDepth, slot->desc.user)) {
            return true;
        }
    }
    return false;
}

bool MapWorldStream_IsFoliageExcluded(const MapWorldStream *stream, float x, float z)
{
    if (!stream) return false;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || !slot->desc.vtable.isFoliageExcluded) continue;
        if (x >= slot->desc.minX - 6.0f && x <= slot->desc.maxX + 6.0f &&
            z >= slot->desc.minZ - 6.0f && z <= slot->desc.maxZ + 6.0f &&
            slot->desc.vtable.isFoliageExcluded(x, z, slot->desc.user)) {
            return true;
        }
    }
    return false;
}

bool MapWorldStream_IsInsideAnyPatch(const MapWorldStream *stream, float x, float z)
{
    if (!stream) return false;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || !slot->desc.terrainPatch) continue;
        if (MapProp_PointInsideRegionPatch(slot->desc.terrainPatch, x, z)) return true;
    }
    return false;
}

bool MapWorldStream_SamplePatchSurface(const MapWorldStream *stream,
                                       float (*heightFn)(float x, float z, void *ctx), void *ctx,
                                       float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    if (!stream || !heightFn) return false;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || !slot->desc.terrainPatch) continue;
        if (MapProp_SampleRegionPatchSurface(slot->desc.terrainPatch, heightFn, ctx,
                                             x, z, outPosition, outNormal)) {
            return true;
        }
    }
    return false;
}

void MapWorldStream_Update(MapWorldStream *stream, float dt, Vector3 focus)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state != MAP_ZONE_ACTIVE || !slot->desc.vtable.update)
            continue;
        slot->desc.vtable.update(dt, focus, slot->desc.user);
    }
}

void MapWorldStream_PrepareFrame(MapWorldStream *stream, Camera3D camera,
                                 const MapLightingController *lighting)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state != MAP_ZONE_ACTIVE || !slot->desc.vtable.prepareFrame)
            continue;
        slot->desc.vtable.prepareFrame(camera, lighting, slot->desc.user);
    }
}

void MapWorldStream_DrawTerrainPatches(const MapWorldStream *stream, Vector3 eye,
                                       float maxDrawDistance, Color tint,
                                       Shader shader, Texture2D diffuseOverride)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || !slot->desc.terrainPatch) continue;
        MapProp_DrawRegionPatch(slot->desc.terrainPatch, eye, maxDrawDistance,
                                tint, shader, diffuseOverride);
    }
}

void MapWorldStream_DrawOpaque(const MapWorldStream *stream, Vector3 eye,
                               const MapSurfaceLightingState *surfaceState)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered) continue;
        if (slot->state == MAP_ZONE_ACTIVE) {
            if (slot->desc.vtable.drawOpaque)
                slot->desc.vtable.drawOpaque(eye, surfaceState, slot->desc.user);
        } else if (slot->desc.vtable.drawProxy && slot->desc.proxyRadius > 0.0f) {
            const float dist = ZoneDistanceToPointXZ(&slot->desc, eye);
            if (dist <= slot->desc.proxyRadius)
                slot->desc.vtable.drawProxy(eye, surfaceState, slot->desc.user);
        }
    }
}

void MapWorldStream_DrawTransparent(const MapWorldStream *stream, Vector3 eye)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state != MAP_ZONE_ACTIVE || !slot->desc.vtable.drawTransparent)
            continue;
        slot->desc.vtable.drawTransparent(eye, slot->desc.user);
    }
}

void MapWorldStream_DrawCasters(const MapWorldStream *stream, Shader depth,
                                bool staticPass, Matrix lightVP)
{
    if (!stream) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state != MAP_ZONE_ACTIVE || !slot->desc.vtable.drawCasters)
            continue;
        slot->desc.vtable.drawCasters(depth, staticPass, lightVP, slot->desc.user);
    }
}

void MapWorldStream_ResolveCollision(const MapWorldStream *stream, Vector3 *pos,
                                     float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!stream || !pos) return;
    for (int i = 0; i < stream->zoneCount; ++i) {
        const MapWorldZoneSlot *slot = &stream->zones[i];
        if (!slot->registered || slot->state != MAP_ZONE_ACTIVE || !slot->desc.vtable.resolveCollision)
            continue;
        const float pad = agentRadius + 4.0f;
        if (pos->x < slot->desc.minX - pad || pos->x > slot->desc.maxX + pad ||
            pos->z < slot->desc.minZ - pad || pos->z > slot->desc.maxZ + pad)
            continue;
        slot->desc.vtable.resolveCollision(pos, agentRadius, stepHeight, inOutGroundY, slot->desc.user);
    }
}

void MapWorldStream_UpdateStaticShadow(MapWorldStream *stream, Vector3 focus,
                                       Vector3 defaultCenter, float defaultRadius,
                                       float recenterThreshold,
                                       MapWorldStaticCasterFn drawCasters, void *user)
{
    if (!stream || !drawCasters) return;
    const float dxDef = focus.x - defaultCenter.x;
    const float dzDef = focus.z - defaultCenter.z;
    const bool nearDefault = (dxDef * dxDef + dzDef * dzDef) <= recenterThreshold * recenterThreshold;

    Vector3 targetCenter = defaultCenter;
    if (!nearDefault) {
        // Snap to a 4m grid to keep static shadow texels stable between recaptures.
        targetCenter = (Vector3){
            floorf(focus.x / 4.0f + 0.5f) * 4.0f,
            0.0f,
            floorf(focus.z / 4.0f + 0.5f) * 4.0f,
        };
    }

    bool moved = false;
    if (stream->hasStaticShadowCenter) {
        const float d2 = (targetCenter.x - stream->staticShadowCenter.x) * (targetCenter.x - stream->staticShadowCenter.x) +
                         (targetCenter.z - stream->staticShadowCenter.z) * (targetCenter.z - stream->staticShadowCenter.z);
        if (d2 > recenterThreshold * recenterThreshold ||
            (nearDefault && d2 > 1.0f)) {
            moved = true;
        }
    }

    if (moved) {
        EnvShadow_InvalidateStaticCache();
    }

    if (EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture(targetCenter, defaultRadius);
        if (EnvShadow_IsCapturing()) {
            drawCasters(EnvShadow_GetDepthShader(), true, user);
            EnvShadow_EndStaticCapture();
            stream->hasStaticShadowCenter = true;
            stream->staticShadowCenter = targetCenter;
            stream->staticShadowRadius = defaultRadius;
        }
    }
}
