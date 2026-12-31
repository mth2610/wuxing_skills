// Validate the shared terrain hook without a graphics context.
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

typedef float (*HeightHook)(float x, float z);
typedef bool (*WaveHook)(void);
static HeightHook slots[4];
static WaveHook waveParams;
static int waveCalls, crackCalls;

static float VC_SeismicWave_GetGroundDisplacementAt(float x, float z)
{
    (void)z;
    ++waveCalls;
    return x;
}
static float EarthCrack_Sample(float x, float z)
{
    (void)x;
    ++crackCalls;
    return z;
}
static bool VC_SeismicWave_GetPrimaryWaveData(void) { return true; }
static void MapManager_RegisterGroundDisplacementHook(int slot, HeightHook fn) { slots[slot] = fn; }
static void MapManager_SetGroundWaveParamsHook(WaveHook fn) { waveParams = fn; }
static float OtherHeight(float x, float z) { (void)x; (void)z; return 0.125f; }

#include "core/composition/earth/earth_ground.inl"

static void CheckPools(int waves, int cracks)
{
    s_activeSeismicWaveCount = waves;
    s_activeEarthCrackCount = cracks;
    EarthGround_SyncHooks();
    assert(slots[0] == OtherHeight && slots[2] == OtherHeight && slots[3] == NULL);
    assert((waveParams != NULL) == (waves > 0));
    assert((slots[1] != NULL) == (waves + cracks > 0));
    // Signed ties go to the crack, and an isolated wave contributes to both
    // of the old channels. Compare the exact old combination on a small grid.
    for (int i = -10; i <= 10; ++i) {
        for (int j = -10; j <= 10; ++j) {
            const float x = 0.05f * i, z = 0.05f * j;
            const float wave = waves ? x : 0.0f;
            const float crack = cracks ? z : 0.0f;
            const float oldSlot1 = fabsf(wave) > fabsf(crack) ? wave : crack;
            waveCalls = crackCalls = 0;
            const float actual = slots[1] ? slots[1](x, z) : 0.0f;
            assert(actual == wave + oldSlot1);
            assert(waveCalls == (waves > 0) && crackCalls == (cracks > 0));
        }
    }
}

int main(void)
{
    slots[0] = slots[2] = OtherHeight;
    CheckPools(0, 0);
    CheckPools(1, 0);
    CheckPools(2, 1);
    CheckPools(1, 2);
    CheckPools(0, 1);
    CheckPools(0, 0);
    puts("Earth displacement parity, single evaluation and idle hook removal passed");
    return 0;
}
