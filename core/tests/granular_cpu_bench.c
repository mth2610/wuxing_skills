/* CPU solver only. Compile from the repository root:
 * cc -std=c99 -O3 -I. -Icore/tests/stubs core/tests/granular_cpu_bench.c -lm -o /tmp/granular-bench
 * Compare signatures on the same compiler, architecture and flags. */
#define CORE_GRANULAR_HEADLESS_TEST 1
#include "core/granular/granular_dem_cpu.inl"
#include <stddef.h>
#include <stdio.h>
#include <time.h>

static uint32_t fingerprint(uint32_t hash, const void *data, size_t len)
{
    const unsigned char *p = data;
    for (size_t i = 0; i < len; i++) hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

static void measure(const char *label, float spacing, GranularWaveKind kind)
{
    enum { COUNT = GRANULAR_CPU_MAX_GRAINS, FRAMES = 120, REPEATS = 5 };
    GranularGrainState grains[COUNT];
    const float dt = 1.0f / 60.0f;
    clock_t ticks = 0;
    uint32_t hash = 2166136261u;
    for (int rep = 0; rep < REPEATS; rep++) {
        for (int i = 0; i < COUNT; i++) {
            grains[i] = (GranularGrainState){
                .position = {((i % 32) - 15.5f) * spacing, 0.04f + 0.009f * (i % 3),
                             ((i / 32) - 11.5f) * spacing},
                .radius = 0.022f + 0.002f * (i % 5), .seed = (float)i / COUNT,
                .lifetime = 3.0f, .materialId = kind ? i % GRANULAR_MAT_COUNT : GRANULAR_MAT_DESERT_SAND
            };
        }
        GranularWaveDesc wave = {
            .kind = kind, .direction = {1, 0.1f, 0}, .length = 4, .duration = 1.6f,
            .radius = 0.45f, .topRadius = 1.5f, .axialSpeed = 6, .waveSpeed = 5,
            .swirlSpeed = 8, .liftAccel = 7, .attackTime = 0.1f, .fadeTime = 0.25f,
            .loopTop = true
        };
        float shear = 0;
        clock_t begin = clock();
        for (int frame = 0; frame < FRAMES; frame++) {
            shear += GranularSim_StepCpuDeterministicWithWaves(
                grains, COUNT, NULL, &wave, kind ? 1 : 0, dt, frame * dt,
                (Vector3){0}, (Vector3){0, 1, 0});
        }
        ticks += clock() - begin;
        /* Owner metadata is external to the solver. Compare the physics
         * payload only so the same probe also runs on pre-owner revisions. */
        for (int i = 0; i < COUNT; i++) {
            hash = fingerprint(hash, &grains[i], offsetof(GranularGrainState, flags) + sizeof(grains[i].flags));
        }
        hash = fingerprint(hash, &shear, sizeof(shear));
    }
    printf("%-10s %.3f ms/step   signature %08x\n", label,
           1000.0 * ticks / CLOCKS_PER_SEC / FRAMES / REPEATS, (unsigned)hash);
}

int main(void)
{
    measure("scattered", 0.165f, GRANULAR_WAVE_NONE);
    measure("packed", 0.042f, GRANULAR_WAVE_NONE);
    measure("jet", 0.085f, GRANULAR_WAVE_TRAVELLING_JET);
    measure("funnel", 0.065f, GRANULAR_WAVE_CONICAL_FUNNEL);
    return 0;
}
