#include "environment/volumetric/gas_sim.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static bool GasSim_Valid(const GasSim *sim) {
    return sim && sim->width >= 3 && sim->width <= GAS_SIM_MAX_X &&
        sim->height >= 3 && sim->height <= GAS_SIM_MAX_Y &&
        sim->depth >= 3 && sim->depth <= GAS_SIM_MAX_Z &&
        sim->cellCount == sim->width * sim->height * sim->depth;
}

static bool GasSim_FiniteVec(GasSimVec3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static int GasSim_Index(const GasSim *sim, int x, int y, int z) {
    return (z * sim->height + y) * sim->width + x;
}

static int GasSim_ClampInt(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static float GasSim_Clamp01(float value) {
    if (!(value > 0.0f)) return 0.0f;
    if (value > 1.0f) return 1.0f;
    return value;
}

static void GasSim_ClearBoundary(const GasSim *sim, float *field) {
    int width = sim->width;
    int height = sim->height;
    int strideZ = width * height;
    size_t rowBytes = (size_t)width * sizeof(float);
    size_t planeBytes = (size_t)strideZ * sizeof(float);
    memset(field, 0, planeBytes);
    memset(field + sim->cellCount - strideZ, 0, planeBytes);
    for (int z = 1; z < sim->depth - 1; ++z) {
        float *plane = field + z * strideZ;
        memset(plane, 0, rowBytes);
        memset(plane + strideZ - width, 0, rowBytes);
        for (int y = 1; y < height - 1; ++y) {
            float *row = plane + y * width;
            row[0] = 0.0f;
            row[width - 1] = 0.0f;
        }
    }
}

static inline float GasSim_ClampBacktrace(float value, float maximum)
{
    // Match max(0, min(value, maximum)), including a NaN backtrace.
    if (!(value < maximum)) return maximum;
    return value > 0.0f ? value : 0.0f;
}

static void GasSim_Advect3(const GasSim *sim,
                           const float *src0, const float *src1, const float *src2,
                           float *restrict dst0, float *restrict dst1, float *restrict dst2,
                           float dt, float diss0, float diss1, float diss2)
{
    float decay0 = expf(-fmaxf(0.0f, diss0) * dt);
    float decay1 = expf(-fmaxf(0.0f, diss1) * dt);
    float decay2 = expf(-fmaxf(0.0f, diss2) * dt);
    float maxX = (float)(sim->width - 1);
    float maxY = (float)(sim->height - 1);
    float maxZ = (float)(sim->depth - 1);
    int strideY = sim->width;
    int strideZ = sim->width * sim->height;

    for (int z = 1; z < sim->depth - 1; ++z) {
        int zOffset = z * strideZ;
        for (int y = 1; y < sim->height - 1; ++y) {
            int rowOffset = zOffset + y * strideY;
            int i = rowOffset + 1;
            for (int x = 1; x < sim->width - 1; ++x, ++i) {
                float vx = sim->velocityX[i], vy = sim->velocityY[i], vz = sim->velocityZ[i];
                if (vx == 0.0f && vy == 0.0f && vz == 0.0f) {
                    dst0[i] = src0[i] * decay0;
                    dst1[i] = src1[i] * decay1;
                    dst2[i] = src2[i] * decay2;
                    continue;
                }
                float px = (float)x - vx * dt;
                float py = (float)y - vy * dt;
                float pz = (float)z - vz * dt;

                px = GasSim_ClampBacktrace(px, maxX);
                py = GasSim_ClampBacktrace(py, maxY);
                pz = GasSim_ClampBacktrace(pz, maxZ);

                /* Coordinates are nonnegative after clamping. */
                int x0 = (int)px;
                int y0 = (int)py;
                int z0 = (int)pz;
                int x1 = GasSim_ClampInt(x0 + 1, 0, sim->width - 1);
                int y1 = GasSim_ClampInt(y0 + 1, 0, sim->height - 1);
                int z1 = GasSim_ClampInt(z0 + 1, 0, sim->depth - 1);

                float tx = px - (float)x0;
                float ty = py - (float)y0;
                float tz = pz - (float)z0;

                int i000 = z0 * strideZ + y0 * strideY + x0;
                int dx = x1 - x0;
                int dy = (y1 - y0) * strideY;
                int dz = (z1 - z0) * strideZ;
                int i100 = i000 + dx;
                int i010 = i000 + dy;
                int i110 = i010 + dx;
                int i001 = i000 + dz;
                int i101 = i001 + dx;
                int i011 = i001 + dy;
                int i111 = i011 + dx;

                /* Field 0 */
                float c00 = src0[i000] + (src0[i100] - src0[i000]) * tx;
                float c10 = src0[i010] + (src0[i110] - src0[i010]) * tx;
                float c01 = src0[i001] + (src0[i101] - src0[i001]) * tx;
                float c11 = src0[i011] + (src0[i111] - src0[i011]) * tx;
                float c0 = c00 + (c10 - c00) * ty;
                float c1 = c01 + (c11 - c01) * ty;
                dst0[i] = (c0 + (c1 - c0) * tz) * decay0;

                /* Field 1 */
                c00 = src1[i000] + (src1[i100] - src1[i000]) * tx;
                c10 = src1[i010] + (src1[i110] - src1[i010]) * tx;
                c01 = src1[i001] + (src1[i101] - src1[i001]) * tx;
                c11 = src1[i011] + (src1[i111] - src1[i011]) * tx;
                c0 = c00 + (c10 - c00) * ty;
                c1 = c01 + (c11 - c01) * ty;
                dst1[i] = (c0 + (c1 - c0) * tz) * decay1;

                /* Field 2 */
                c00 = src2[i000] + (src2[i100] - src2[i000]) * tx;
                c10 = src2[i010] + (src2[i110] - src2[i010]) * tx;
                c01 = src2[i001] + (src2[i101] - src2[i001]) * tx;
                c11 = src2[i011] + (src2[i111] - src2[i011]) * tx;
                c0 = c00 + (c10 - c00) * ty;
                c1 = c01 + (c11 - c01) * ty;
                dst2[i] = (c0 + (c1 - c0) * tz) * decay2;
            }
        }
    }
    GasSim_ClearBoundary(sim, dst0);
    GasSim_ClearBoundary(sim, dst1);
    GasSim_ClearBoundary(sim, dst2);
}

static void GasSim_Swap(float **a, float **b) {
    float *temp = *a;
    *a = *b;
    *b = temp;
}

GasSimConfig GasSim_DefaultConfig(void) {
    GasSimConfig config;
    config.buoyancy = 3.0f;
    config.smokeWeight = 0.25f;
    config.vorticityStrength = 1.6f;
    config.velocityDissipation = 0.15f;
    config.densityDissipation = 0.35f;
    config.temperatureDissipation = 1.0f;
    config.reactionDissipation = 1.8f;
    config.pressureIterations = 8;
    return config;
}

static void GasSim_ApplyVorticityConfinement(GasSim *sim, float dt,
                                              float strength) {
    if (strength <= 0.0f) return;

    /* Reuse the advected-velocity scratch fields for curl. scalarScratchA is
     * free until scalar advection below. This keeps the mobile path allocation
     * free while restoring the small eddies lost by semi-Lagrangian advection. */
    for (int z = 1; z < sim->depth - 1; ++z) {
        for (int y = 1; y < sim->height - 1; ++y) {
            for (int x = 1; x < sim->width - 1; ++x) {
                int i = GasSim_Index(sim, x, y, z);
                float curlX = 0.5f * (
                    sim->velocityZ[GasSim_Index(sim, x, y + 1, z)] -
                    sim->velocityZ[GasSim_Index(sim, x, y - 1, z)] -
                    sim->velocityY[GasSim_Index(sim, x, y, z + 1)] +
                    sim->velocityY[GasSim_Index(sim, x, y, z - 1)]);
                float curlY = 0.5f * (
                    sim->velocityX[GasSim_Index(sim, x, y, z + 1)] -
                    sim->velocityX[GasSim_Index(sim, x, y, z - 1)] -
                    sim->velocityZ[GasSim_Index(sim, x + 1, y, z)] +
                    sim->velocityZ[GasSim_Index(sim, x - 1, y, z)]);
                float curlZ = 0.5f * (
                    sim->velocityY[GasSim_Index(sim, x + 1, y, z)] -
                    sim->velocityY[GasSim_Index(sim, x - 1, y, z)] -
                    sim->velocityX[GasSim_Index(sim, x, y + 1, z)] +
                    sim->velocityX[GasSim_Index(sim, x, y - 1, z)]);
                sim->velocityScratchX[i] = curlX;
                sim->velocityScratchY[i] = curlY;
                sim->velocityScratchZ[i] = curlZ;
                sim->scalarScratchA[i] = sqrtf(curlX * curlX + curlY * curlY +
                                               curlZ * curlZ);
            }
        }
    }
    GasSim_ClearBoundary(sim, sim->scalarScratchA);

    for (int z = 1; z < sim->depth - 1; ++z) {
        for (int y = 1; y < sim->height - 1; ++y) {
            for (int x = 1; x < sim->width - 1; ++x) {
                int i = GasSim_Index(sim, x, y, z);
                float nx = 0.5f * (
                    sim->scalarScratchA[GasSim_Index(sim, x + 1, y, z)] -
                    sim->scalarScratchA[GasSim_Index(sim, x - 1, y, z)]);
                float ny = 0.5f * (
                    sim->scalarScratchA[GasSim_Index(sim, x, y + 1, z)] -
                    sim->scalarScratchA[GasSim_Index(sim, x, y - 1, z)]);
                float nz = 0.5f * (
                    sim->scalarScratchA[GasSim_Index(sim, x, y, z + 1)] -
                    sim->scalarScratchA[GasSim_Index(sim, x, y, z - 1)]);
                float inverseLength = 1.0f / fmaxf(sqrtf(nx * nx + ny * ny +
                                                         nz * nz), 1.0e-5f);
                nx *= inverseLength;
                ny *= inverseLength;
                nz *= inverseLength;
                float curlX = sim->velocityScratchX[i];
                float curlY = sim->velocityScratchY[i];
                float curlZ = sim->velocityScratchZ[i];
                float scale = dt * strength;
                sim->velocityX[i] += (ny * curlZ - nz * curlY) * scale;
                sim->velocityY[i] += (nz * curlX - nx * curlZ) * scale;
                sim->velocityZ[i] += (nx * curlY - ny * curlX) * scale;
            }
        }
    }
}

bool GasSim_Init(GasSim *sim, int width, int height, int depth) {
    if (sim == NULL || width < 3 || height < 3 || depth < 3 ||
        width > GAS_SIM_MAX_X || height > GAS_SIM_MAX_Y || depth > GAS_SIM_MAX_Z) {
        return false;
    }
    memset(sim, 0, sizeof(*sim));
    sim->width = width;
    sim->height = height;
    sim->depth = depth;
    sim->cellCount = width * height * depth;
    return true;
}

void GasSim_Clear(GasSim *sim) {
    if (!GasSim_Valid(sim)) return;
    int width = sim->width;
    int height = sim->height;
    int depth = sim->depth;
    memset(sim, 0, sizeof(*sim));
    sim->width = width;
    sim->height = height;
    sim->depth = depth;
    sim->cellCount = width * height * depth;
}

int GasSim_GetCellCount(const GasSim *sim) {
    return GasSim_Valid(sim) ? sim->cellCount : 0;
}

void GasSim_InjectSphere(GasSim *sim, GasSimInjection injection) {
    if (!GasSim_Valid(sim) || !isfinite(injection.radius) || injection.radius <= 0.0f ||
        !GasSim_FiniteVec(injection.position) || !GasSim_FiniteVec(injection.velocity) ||
        !isfinite(injection.density) || !isfinite(injection.temperature) ||
        !isfinite(injection.reaction)) return;
    float shortest = (float)sim->width;
    if ((float)sim->height < shortest) shortest = (float)sim->height;
    if ((float)sim->depth < shortest) shortest = (float)sim->depth;
    // Clamp only the conversion bounds, not the authored falloff.
    float radius = fmaxf(0.5f, fminf(injection.radius, 1e10f) * shortest);
    float invRadius = 1.0f / radius;
    float radiusSq = radius * radius;
    float cx = GasSim_Clamp01(injection.position.x) * (float)(sim->width - 1);
    float cy = GasSim_Clamp01(injection.position.y) * (float)(sim->height - 1);
    float cz = GasSim_Clamp01(injection.position.z) * (float)(sim->depth - 1);

    int minX = GasSim_ClampInt((int)floorf(fmaxf(cx - radius, 1.0f)), 1, sim->width - 2);
    int maxX = GasSim_ClampInt((int)ceilf(fminf(cx + radius, (float)(sim->width - 2))), 1, sim->width - 2);
    int minY = GasSim_ClampInt((int)floorf(fmaxf(cy - radius, 1.0f)), 1, sim->height - 2);
    int maxY = GasSim_ClampInt((int)ceilf(fminf(cy + radius, (float)(sim->height - 2))), 1, sim->height - 2);
    int minZ = GasSim_ClampInt((int)floorf(fmaxf(cz - radius, 1.0f)), 1, sim->depth - 2);
    int maxZ = GasSim_ClampInt((int)ceilf(fminf(cz + radius, (float)(sim->depth - 2))), 1, sim->depth - 2);
    for (int z = minZ; z <= maxZ; ++z) {
        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                float dx = (float)x - cx;
                float dy = (float)y - cy;
                float dz = (float)z - cz;
                float distanceSq = dx * dx + dy * dy + dz * dz;
                if (distanceSq >= radiusSq) continue;
                float falloff = 1.0f - sqrtf(distanceSq) * invRadius;
                falloff *= falloff * (3.0f - 2.0f * falloff);
                int i = GasSim_Index(sim, x, y, z);
                sim->velocityX[i] += injection.velocity.x * falloff;
                sim->velocityY[i] += injection.velocity.y * falloff;
                sim->velocityZ[i] += injection.velocity.z * falloff;
                sim->density[i] = GasSim_Clamp01(sim->density[i] + injection.density * falloff);
                sim->temperature[i] = GasSim_Clamp01(sim->temperature[i] + injection.temperature * falloff);
                sim->reaction[i] = GasSim_Clamp01(sim->reaction[i] + injection.reaction * falloff);
            }
        }
    }
}

float GasSim_GetMeanAbsDivergence(const GasSim *sim) {
    if (!GasSim_Valid(sim)) return 0.0f;
    double sum = 0.0;
    int count = 0;
    for (int z = 1; z < sim->depth - 1; ++z) {
        for (int y = 1; y < sim->height - 1; ++y) {
            for (int x = 1; x < sim->width - 1; ++x) {
                float dx = sim->velocityX[GasSim_Index(sim, x + 1, y, z)] -
                           sim->velocityX[GasSim_Index(sim, x - 1, y, z)];
                float dy = sim->velocityY[GasSim_Index(sim, x, y + 1, z)] -
                           sim->velocityY[GasSim_Index(sim, x, y - 1, z)];
                float dz = sim->velocityZ[GasSim_Index(sim, x, y, z + 1)] -
                           sim->velocityZ[GasSim_Index(sim, x, y, z - 1)];
                sum += fabsf(0.5f * (dx + dy + dz));
                ++count;
            }
        }
    }
    return count > 0 ? (float)(sum / (double)count) : 0.0f;
}

static void GasSim_PressureIteration(int width, int height, int depth,
                                     const float *restrict divergence,
                                     const float *restrict pressure,
                                     float *restrict next)
{
    const int plane = width * height;
    const float inv6 = 1.0f / 6.0f;
    for (int z = 1; z < depth - 1; ++z) {
        for (int y = 1; y < height - 1; ++y) {
            int i = z * plane + y * width + 1;
            for (int x = 1; x < width - 1; ++x, ++i) {
                next[i] = (divergence[i] +
                    pressure[i - 1] + pressure[i + 1] +
                    pressure[i - width] + pressure[i + width] +
                    pressure[i - plane] + pressure[i + plane]) * inv6;
            }
        }
    }
}

void GasSim_ProjectVelocity(GasSim *sim, int pressureIterations) {
    if (!GasSim_Valid(sim)) return;
    if (pressureIterations < 1) pressureIterations = 1;
    if (pressureIterations > 64) pressureIterations = 64;
    // Pick the initial source by iteration parity so the result always lands
    // in the public pressure array; only destination boundary needs clearing.
    float *pressure = (pressureIterations & 1) ? sim->pressureScratch : sim->pressure;
    float *scratch = (pressureIterations & 1) ? sim->pressure : sim->pressureScratch;
    memset(pressure, 0, (size_t)sim->cellCount * sizeof(float));
    GasSim_ClearBoundary(sim, scratch);

    int w = sim->width;
    int h = sim->height;
    int d = sim->depth;
    int strideY = w;
    int strideZ = w * h;

    for (int z = 1; z < d - 1; ++z) {
        int zOffset = z * strideZ;
        for (int y = 1; y < h - 1; ++y) {
            int rowOffset = zOffset + y * strideY;
            int i = rowOffset + 1;
            for (int x = 1; x < w - 1; ++x, ++i) {
                sim->divergence[i] = -0.5f * (
                    sim->velocityX[i + 1] -
                    sim->velocityX[i - 1] +
                    sim->velocityY[i + strideY] -
                    sim->velocityY[i - strideY] +
                    sim->velocityZ[i + strideZ] -
                    sim->velocityZ[i - strideZ]);
            }
        }
    }

    for (int iteration = 0; iteration < pressureIterations; ++iteration) {
        GasSim_PressureIteration(w, h, d, sim->divergence, pressure, scratch);
        GasSim_Swap(&pressure, &scratch);
    }

    for (int z = 1; z < d - 1; ++z) {
        int zOffset = z * strideZ;
        for (int y = 1; y < h - 1; ++y) {
            int rowOffset = zOffset + y * strideY;
            int i = rowOffset + 1;
            for (int x = 1; x < w - 1; ++x, ++i) {
                sim->velocityX[i] -= 0.5f * (
                    sim->pressure[i + 1] -
                    sim->pressure[i - 1]);
                sim->velocityY[i] -= 0.5f * (
                    sim->pressure[i + strideY] -
                    sim->pressure[i - strideY]);
                sim->velocityZ[i] -= 0.5f * (
                    sim->pressure[i + strideZ] -
                    sim->pressure[i - strideZ]);
            }
        }
    }
    GasSim_ClearBoundary(sim, sim->velocityX);
    GasSim_ClearBoundary(sim, sim->velocityY);
    GasSim_ClearBoundary(sim, sim->velocityZ);
}

void GasSim_Step(GasSim *sim, float dt, const GasSimConfig *config) {
    if (!GasSim_Valid(sim) || !config || !isfinite(dt) || dt <= 0.0f ||
        !isfinite(config->buoyancy) || !isfinite(config->smokeWeight) ||
        !isfinite(config->vorticityStrength) || !isfinite(config->velocityDissipation) ||
        !isfinite(config->densityDissipation) || !isfinite(config->temperatureDissipation) ||
        !isfinite(config->reactionDissipation)) return;
    if (dt > 0.1f) dt = 0.1f;

    GasSim_Advect3(sim, sim->velocityX, sim->velocityY, sim->velocityZ,
                   sim->velocityScratchX, sim->velocityScratchY, sim->velocityScratchZ,
                   dt, config->velocityDissipation, config->velocityDissipation,
                   config->velocityDissipation);
    memcpy(sim->velocityX, sim->velocityScratchX,
           (size_t)sim->cellCount * sizeof(float));
    memcpy(sim->velocityZ, sim->velocityScratchZ,
           (size_t)sim->cellCount * sizeof(float));

    for (int i = 0; i < sim->cellCount; ++i) {
        sim->velocityY[i] = sim->velocityScratchY[i] + dt * (config->buoyancy * sim->temperature[i] -
                                   config->smokeWeight * sim->density[i]);
    }
    GasSim_ApplyVorticityConfinement(sim, dt, config->vorticityStrength);
    GasSim_ProjectVelocity(sim, config->pressureIterations);

    GasSim_Advect3(sim, sim->density, sim->temperature, sim->reaction,
                   sim->scalarScratchA, sim->scalarScratchB, sim->scalarScratchC,
                   dt, config->densityDissipation, config->temperatureDissipation,
                   config->reactionDissipation);
    memcpy(sim->density, sim->scalarScratchA,
           (size_t)sim->cellCount * sizeof(float));
    memcpy(sim->temperature, sim->scalarScratchB,
           (size_t)sim->cellCount * sizeof(float));
    memcpy(sim->reaction, sim->scalarScratchC,
           (size_t)sim->cellCount * sizeof(float));
}

float GasSim_GetTotalDensity(const GasSim *sim) {
    if (!GasSim_Valid(sim)) return 0.0f;
    double sum = 0.0;
    for (int i = 0; i < sim->cellCount; ++i) sum += sim->density[i];
    return (float)sum;
}

float GasSim_GetDensityCenterY(const GasSim *sim) {
    if (!GasSim_Valid(sim)) return 0.0f;
    double weightedY = 0.0;
    double weight = 0.0;
    for (int z = 0; z < sim->depth; ++z) {
        for (int y = 0; y < sim->height; ++y) {
            for (int x = 0; x < sim->width; ++x) {
                float density = sim->density[GasSim_Index(sim, x, y, z)];
                weightedY += density * (double)y;
                weight += density;
            }
        }
    }
    return weight > 1.0e-8 ? (float)(weightedY / (weight * (double)(sim->height - 1))) : 0.0f;
}

float GasSim_GetMaxTemperature(const GasSim *sim) {
    float maximum = 0.0f;
    if (!GasSim_Valid(sim)) return maximum;
    for (int i = 0; i < sim->cellCount; ++i)
        if (sim->temperature[i] > maximum) maximum = sim->temperature[i];
    return maximum;
}

float GasSim_GetMaxReaction(const GasSim *sim) {
    float maximum = 0.0f;
    if (!GasSim_Valid(sim)) return maximum;
    for (int i = 0; i < sim->cellCount; ++i)
        if (sim->reaction[i] > maximum) maximum = sim->reaction[i];
    return maximum;
}

bool GasSim_IsFinite(const GasSim *sim) {
    if (!GasSim_Valid(sim)) return false;
    for (int i = 0; i < sim->cellCount; ++i) {
        if (!isfinite(sim->velocityX[i]) || !isfinite(sim->velocityY[i]) ||
            !isfinite(sim->velocityZ[i]) || !isfinite(sim->density[i]) ||
            !isfinite(sim->temperature[i]) || !isfinite(sim->reaction[i])) {
            return false;
        }
    }
    return true;
}
