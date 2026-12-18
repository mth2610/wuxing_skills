#ifndef MAP_BRIDGE_H
#define MAP_BRIDGE_H

#include "raylib.h"
#include <math.h>
#include <stdbool.h>

// The endpoints lie on the finished walking surface. Both kits emit these
// exact eight planar spans, including when the banks have different heights.
enum { MAP_BRIDGE_SPANS = 8 };
typedef struct {
    Vector3 start, end;
    float width, rise;
    bool covered;
} MapBridge;

static inline MapBridge MapBridge_Foot(Vector3 start, Vector3 end, float width, float rise)
{
    start.y += 0.12f;
    end.y += 0.12f;
    return (MapBridge){start, end, width, rise, false};
}

static inline MapBridge MapBridge_Arched(Vector3 center, float yawDeg, float length,
                                         float width, float rise, float waterY)
{
    const float angle = yawDeg * DEG2RAD;
    const float dx = sinf(angle) * length * 0.5f, dz = cosf(angle) * length * 0.5f;
    const float y = waterY + 1.10f;
    return (MapBridge){{center.x - dx, y, center.z - dz}, {center.x + dx, y, center.z + dz},
                       width, rise, true};
}

static inline float MapBridge_Height(const MapBridge *bridge, int joint)
{
    const float t = (float)joint / MAP_BRIDGE_SPANS;
    const float arch = bridge->covered ? 4.0f * t * (1.0f - t) : sinf(PI * t);
    return bridge->start.y + (bridge->end.y - bridge->start.y) * t + bridge->rise * arch;
}

static inline bool MapBridge_Sample(const MapBridge *bridge, float x, float z,
                                    Vector3 *position, Vector3 *normal)
{
    const float dx = bridge->end.x - bridge->start.x, dz = bridge->end.z - bridge->start.z;
    const float len2 = dx * dx + dz * dz;
    const float px = x - bridge->start.x, pz = z - bridge->start.z;
    const float along = px * dx + pz * dz, across = px * dz - pz * dx;
    if (len2 < 0.64f || bridge->width <= 0.0f || along < 0.0f || along > len2 ||
        across * across > 0.25f * bridge->width * bridge->width * len2) return false;
    if (!position && !normal) return true;
    const float u = along * MAP_BRIDGE_SPANS / len2;
    const int i = u >= MAP_BRIDGE_SPANS ? MAP_BRIDGE_SPANS - 1 : (int)u;
    const float y0 = MapBridge_Height(bridge, i);
    const float dy = MapBridge_Height(bridge, i + 1) - y0;
    if (position) *position = (Vector3){x, y0 + (u - i) * dy, z};
    if (normal) {
        const float slope = dy * MAP_BRIDGE_SPANS / len2;
        const float ny = 1.0f / sqrtf(1.0f + slope * slope * len2);
        *normal = (Vector3){-dx * slope * ny, ny, -dz * slope * ny};
    }
    return true;
}

#endif
