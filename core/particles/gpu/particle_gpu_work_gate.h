#ifndef WUXING_PARTICLE_GPU_WORK_GATE_H
#define WUXING_PARTICLE_GPU_WORK_GATE_H

#include <stdbool.h>
#include <math.h>
#include <float.h>

/* The compute clock advances even before the first particle is spawned.
 * When running on the CPU/VBO fallback path, the clock also advances once
 * particles have spawned so time-dependent ForceFields and Wind turbulence
 * animate properly instead of freezing at t = 0. */
static inline bool GpuParticleWork_BeginUpdate(bool initialized, bool compute,
                                               bool hasSpawned, float dt,
                                               float *elapsed)
{
    if (!initialized || !elapsed || !isfinite(dt) || dt < 0.0f || !isfinite(*elapsed)) return false;
    if (compute || hasSpawned) {
        double next = (double)*elapsed + (double)dt;
        if (next > FLT_MAX) return false;
        *elapsed = (float)next;
    }
    return hasSpawned;
}

#endif
