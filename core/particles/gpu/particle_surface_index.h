#ifndef WUXING_PARTICLE_SURFACE_INDEX_H
#define WUXING_PARTICLE_SURFACE_INDEX_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define GPU_SURFACE_MAX_STREAMS 32

typedef struct GpuSurfaceRoute {
    int emitterId;
    float materialId;
} GpuSurfaceRoute;

/* std430 mirror: a uint followed by a float, stride 8 bytes. */
typedef struct GpuSurfaceIndex {
    uint32_t particleIndex;
    float materialId;
} GpuSurfaceIndex;

typedef struct GpuSurfaceRouting {
    float emitterId, renderMode;
} GpuSurfaceRouting;

static inline GpuSurfaceRouting GpuSurfaceRouting_Read(const void *slot,
                                                      size_t emitterOffset,
                                                      size_t modeOffset)
{
    GpuSurfaceRouting routing;
    memcpy(&routing.emitterId, (const unsigned char *)slot + emitterOffset, sizeof(float));
    memcpy(&routing.renderMode, (const unsigned char *)slot + modeOffset, sizeof(float));
    return routing;
}

/* Open addressing for several streams. The float comparison below remains
 * authoritative. Fold +/-0 to the same key and keep the first duplicate. */
static inline unsigned GpuSurfaceIndex_Hash(float owner)
{
    uint32_t bits = 0;
    if (owner != 0.0f) memcpy(&bits, &owner, sizeof bits);
    bits ^= bits >> 16;
    return (bits * UINT32_C(2654435761)) >> 26;
}

/* Routing metadata is written at spawn and remains valid until ring overwrite.
 * Deliberately do not inspect CPU active/life: GPU arrival may differ from the
 * event shadow. GPU vertex/fragment stages retain authoritative life rejection.
 * Duplicate routes select the first material, preserving a single splat/slot.
 * Returns -1 for invalid input or insufficient output capacity; never truncates. */
static inline int GpuSurfaceIndex_Build(const void *particles, int particleCount,
                                       size_t stride, size_t emitterOffset,
                                       size_t modeOffset,
                                       const GpuSurfaceRoute *routes, int routeCount,
                                       GpuSurfaceIndex *output, int capacity)
{
    if (!particles || !routes || !output || particleCount < 0 || capacity < 0 ||
        routeCount < 0 || routeCount > GPU_SURFACE_MAX_STREAMS ||
        stride < sizeof(float) || emitterOffset > stride - sizeof(float) ||
        modeOffset > stride - sizeof(float) || (size_t)particleCount > SIZE_MAX / stride)
        return -1;
    if (particleCount == 0 || routeCount == 0)
        return 0;

    /* Tiền chuyển đổi emitterId sang float một lần để tránh ép kiểu int->float
     * lặp lại (particleCount * routeCount) lần trong vòng lặp nóng. */
    float routeEmitterIds[GPU_SURFACE_MAX_STREAMS];
    for (int r = 0; r < routeCount; ++r) {
        routeEmitterIds[r] = (float)routes[r].emitterId;
    }

    int count = 0;
    const unsigned char *cursor = (const unsigned char *)particles;

    if (routeCount == 1) {
        const float targetEmitter = routeEmitterIds[0];
        const float targetMaterial = routes[0].materialId;
        for (int i = 0; i < particleCount; ++i, cursor += stride) {
            GpuSurfaceRouting routing = GpuSurfaceRouting_Read(cursor, emitterOffset, modeOffset);
            if (routing.renderMode != 3.0f || routing.emitterId != targetEmitter)
                continue;
            if (count >= capacity) return -1;
            output[count++] = (GpuSurfaceIndex){(uint32_t)i, targetMaterial};
        }
        return count;
    }

    if (routeCount > 4 && sizeof(float) == sizeof(uint32_t)) {
        /* 64 entries, at most 32 keys. Store route + 1, zero is empty. */
        unsigned char table[64] = {0};
        for (int r = 0; r < routeCount; ++r) {
            unsigned h = GpuSurfaceIndex_Hash(routeEmitterIds[r]);
            while (table[h] && routeEmitterIds[table[h]-1] != routeEmitterIds[r])
                h = (h+1u) & 63u;
            if (!table[h]) table[h] = (unsigned char)(r+1);
        }
        for (int i = 0; i < particleCount; ++i, cursor += stride) {
            GpuSurfaceRouting routing = GpuSurfaceRouting_Read(cursor, emitterOffset, modeOffset);
            if (routing.renderMode != 3.0f) continue;
            unsigned h = GpuSurfaceIndex_Hash(routing.emitterId);
            while (table[h] && routeEmitterIds[table[h]-1] != routing.emitterId)
                h = (h+1u) & 63u;
            if (!table[h]) continue;
            if (count >= capacity) return -1;
            output[count++] = (GpuSurfaceIndex){(uint32_t)i, routes[table[h]-1].materialId};
        }
        return count;
    }

    for (int i = 0; i < particleCount; ++i, cursor += stride) {
        GpuSurfaceRouting routing = GpuSurfaceRouting_Read(cursor, emitterOffset, modeOffset);
        if (routing.renderMode != 3.0f) continue;
        for (int r = 0; r < routeCount; ++r) {
            if (routing.emitterId != routeEmitterIds[r]) continue;
            if (count >= capacity) return -1;
            output[count++] = (GpuSurfaceIndex){(uint32_t)i, routes[r].materialId};
            break;
        }
    }
    return count;
}

#endif
