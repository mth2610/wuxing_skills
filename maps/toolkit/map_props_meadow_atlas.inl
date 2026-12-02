// The sampler stores two biased signed 12-bit offsets as an exact integer in
// each float32 lane. Width, phase, RGB24, metadata and the tuft root stay exact.
#define NATURE_PACKED_PARAMETER_COLUMNS 4
#define NATURE_ATLAS_OFFSET_BIAS 2047
// Supports authored broad-leaf tufts with long lateral curves. This bounds
// half a quantization step to less than 1 mm before FP32 world translation.
#define NATURE_ATLAS_MAX_OFFSET 4.0f

static float NatureAtlas_PackPair(float a, float b, float invQuantum)
{
    const unsigned int lo = (unsigned int)(a * invQuantum + (NATURE_ATLAS_OFFSET_BIAS + 0.5f));
    const unsigned int hi = (unsigned int)(b * invQuantum + (NATURE_ATLAS_OFFSET_BIAS + 0.5f));
    return (float)(lo | (hi << 12));
}

static bool NatureAtlas_PackBlade(const Vector4 raw[5], Vector4 packed[4])
{
    float delta[12];
    float reach = 0.0f;
    for (int point = 0; point < 4; ++point)
    {
        const float x = raw[point].x - raw[4].x;
        const float y = raw[point].y - raw[4].y;
        const float z = raw[point].z - raw[4].z;
        if (!isfinite(x) || !isfinite(y) || !isfinite(z)) return false;
        reach = fmaxf(reach, fmaxf(fabsf(x), fmaxf(fabsf(y), fabsf(z))));
        delta[3 * point] = x;
        delta[3 * point + 1] = y;
        delta[3 * point + 2] = z;
    }
    if (reach > NATURE_ATLAS_MAX_OFFSET) return false;
    // The minimum avoids a reciprocal overflow for tiny and zero-length blades.
    const float quantum = fmaxf(reach, 1e-5f) / NATURE_ATLAS_OFFSET_BIAS;
    const float invQuantum = 1.0f / quantum;
    packed[0] = (Vector4){
        NatureAtlas_PackPair(delta[0], delta[1], invQuantum),
        NatureAtlas_PackPair(delta[2], delta[3], invQuantum),
        NatureAtlas_PackPair(delta[4], delta[5], invQuantum),
        raw[0].w
    };
    packed[1] = (Vector4){
        NatureAtlas_PackPair(delta[6], delta[7], invQuantum),
        NatureAtlas_PackPair(delta[8], delta[9], invQuantum),
        NatureAtlas_PackPair(delta[10], delta[11], invQuantum),
        raw[1].w
    };
    packed[2] = (Vector4){raw[2].w, raw[3].w, quantum, 0.0f};
    packed[3] = raw[4];
    return true;
}
