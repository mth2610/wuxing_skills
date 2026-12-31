// Shared CPU terrain receiver for Seismic Wave and Earth Crack.
// Included once by earth.inl, before the two effect pools.
static int s_activeSeismicWaveCount;
static int s_activeEarthCrackCount;
static float EarthCrack_Sample(float x, float z);

static float EarthGround_Dominant(float x, float z, float wave)
{
    const float crack = s_activeEarthCrackCount ? EarthCrack_Sample(x, z) : 0.0f;
    return fabsf(wave) > fabsf(crack) ? wave : crack;
}

static float EarthGround_Displacement(float x, float z)
{
    // Preserve the former sum of two slots, including the seismic contribution
    // in the crack channel. Evaluate the moving packet just once per vertex.
    const float wave = s_activeSeismicWaveCount ? VC_SeismicWave_GetGroundDisplacementAt(x, z) : 0.0f;
    const float dominant = EarthGround_Dominant(x, z, wave);
    return (isfinite(wave) ? wave : 0.0f) + (isfinite(dominant) ? dominant : 0.0f);
}

static void EarthGround_SyncHooks(void)
{
    const bool waves = s_activeSeismicWaveCount > 0;
    const bool displaced = waves || s_activeEarthCrackCount > 0;
    MapManager_RegisterGroundDisplacementHook(1, displaced ? EarthGround_Displacement : NULL);
    MapManager_SetGroundWaveParamsHook(waves ? VC_SeismicWave_GetPrimaryWaveData : NULL);
}
