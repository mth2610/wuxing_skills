#ifndef WUXING_PARTICLE_FIELD_LEASE_H
#define WUXING_PARTICLE_FIELD_LEASE_H
#include <stddef.h>
#include <stdbool.h>
#include <math.h>

typedef struct GpuParticleFieldLease {
    const void *field;
    float remaining;
} GpuParticleFieldLease;

/* Optional exact per-slot key. Keep pointer identity separately for InUse().
 * Axis values are copied, never borrowed. Zero lifetime is lookup-only. */
typedef struct GpuParticleFieldLeaseKey { float origin[3], direction[3]; } GpuParticleFieldLeaseKey;

/* At most two keys change on spawn. Save only the records actually modified.
 * Undo in reverse order when parent registration fails, even for equal keys. */
typedef struct GpuParticleFieldUndo {
    int slot;
    GpuParticleFieldLease lease;
    GpuParticleFieldLeaseKey key;
} GpuParticleFieldUndo;

static inline int GpuParticleFieldLease_RegisterTracked(GpuParticleFieldLease *leases,
    GpuParticleFieldLeaseKey *keys, int capacity, const void *field,
    const GpuParticleFieldLeaseKey *key, float lifetime, GpuParticleFieldUndo *undo)
{
    if (undo) undo->slot = -1;
    if (!leases || !field || capacity <= 0 || !isfinite(lifetime) || lifetime < 0.0f ||
        ((keys == NULL) != (key == NULL))) return -1;
    if (key) for (int j=0;j<3;j++)
        if (!isfinite(key->origin[j]) || !isfinite(key->direction[j])) return -1;
    int freeSlot = -1;
    for (int i = 0; i < capacity; ++i) {
        bool live = leases[i].field && isfinite(leases[i].remaining) && leases[i].remaining > 0.0f;
        if (!live) { if (freeSlot < 0) freeSlot = i; continue; }
        if (leases[i].field != field) continue;
        bool match = true;
        if (keys) for (int j=0;j<3;j++)
            if (keys[i].origin[j] != key->origin[j] || keys[i].direction[j] != key->direction[j]) match=false;
        if (!match) continue;
        if (lifetime > leases[i].remaining) {
            if (undo) {
                undo->slot = i;
                undo->lease = leases[i];
                if (keys) undo->key = keys[i];
            }
            leases[i].remaining = lifetime;
        }
        return i;
    }
    if (freeSlot < 0 || lifetime <= 0.0f) return -1;
    if (undo) {
        undo->slot = freeSlot;
        undo->lease = leases[freeSlot];
        if (keys) undo->key = keys[freeSlot];
    }
    leases[freeSlot] = (GpuParticleFieldLease){field, lifetime};
    if (keys) keys[freeSlot] = *key;
    return freeSlot;
}

static inline int GpuParticleFieldLease_RegisterKeyed(GpuParticleFieldLease *leases,
    GpuParticleFieldLeaseKey *keys, int capacity, const void *field,
    const GpuParticleFieldLeaseKey *key, float lifetime)
{
    return GpuParticleFieldLease_RegisterTracked(leases, keys, capacity,
                                                  field, key, lifetime, NULL);
}

/* Legacy pointer-only registry for callers that do not need dynamic axes. */
static inline int GpuParticleFieldLease_Register(GpuParticleFieldLease *leases,
    int capacity, const void *field, float lifetime)
{
    return GpuParticleFieldLease_RegisterKeyed(leases, NULL, capacity, field, NULL, lifetime);
}

/* Uses the same float subtraction and dt as CPU/GPU life. Compute decrements
 * life and rejects expired particles before consulting force slots, so clearing
 * an expired lease before packing cannot remove a still-live user's force. */
static inline void GpuParticleFieldLease_Advance(GpuParticleFieldLease *leases,
                                                int capacity, float dt)
{
    if (!leases || capacity <= 0 || !(dt > 0.0f) || !isfinite(dt)) return;
    for (int i = 0; i < capacity; ++i) {
        if (!leases[i].field) continue;
        leases[i].remaining -= dt;
        if (!isfinite(leases[i].remaining) || leases[i].remaining <= 0.0f)
            leases[i] = (GpuParticleFieldLease){NULL, 0.0f};
    }
}

/* Returns the Tight Upper Bound (1 + highest active slot index), or 0 if empty.
 * Allows callers to shrink the active SSBO upload span when trailing leases expire. */
static inline int GpuParticleFieldLease_ActiveSpan(const GpuParticleFieldLease *leases,
                                                  int capacity)
{
    if (!leases || capacity <= 0) return 0;
    for (int i = capacity - 1; i >= 0; --i) {
        if (leases[i].field && isfinite(leases[i].remaining) && leases[i].remaining > 0.0f)
            return i + 1;
    }
    return 0;
}

/* Pointer identity only; never dereference caller-owned storage. */
static inline bool GpuParticleFieldLease_InUse(const GpuParticleFieldLease *leases,
                                              int capacity, const void *field)
{
    if (!leases || !field || capacity <= 0) return false;
    for (int i = 0; i < capacity; ++i)
        if (leases[i].field == field && isfinite(leases[i].remaining) && leases[i].remaining > 0.0f) return true;
    return false;
}

#endif
