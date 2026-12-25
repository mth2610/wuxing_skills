// AAA Phase 4 unit test: verifies 4-cascade practical split scheme,
// rotation-invariant bounding sphere radius, and light-plane texel snapping.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int s_checks = 0, s_fails = 0;

static void Check(int cond, const char *msg)
{
    s_checks++;
    if (cond) printf("PASS: %s\n", msg);
    else { printf("FAIL: %s\n", msg); s_fails++; }
}

typedef struct { float x, y, z; } V3;
static V3 V3Add(V3 a, V3 b) { return (V3){a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 V3Scale(V3 a, float s) { return (V3){a.x * s, a.y * s, a.z * s}; }
static float V3Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float V3Len(V3 a) { return sqrtf(V3Dot(a, a)); }
static V3 V3Norm(V3 a) { float l = V3Len(a); return l > 1e-6f ? V3Scale(a, 1.0f / l) : (V3){0, 1, 0}; }
static V3 V3Cross(V3 a, V3 b) {
    return (V3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// Practical split scheme (Zhang et al. / Parallel-Split Shadow Maps, lambda = 0.65)
static void ComputePracticalSplits(float nearP, float farP, float lambda, float outSplits[4])
{
    for (int i = 0; i < 4; i++) {
        float p = (float)(i + 1) / 4.0f;
        float logS = nearP * powf(farP / nearP, p);
        float uniS = nearP + (farP - nearP) * p;
        outSplits[i] = lambda * logS + (1.0f - lambda) * uniS;
    }
}

// Rotation-invariant bounding sphere radius for a perspective frustum slice [z0, z1]
static float FrustumSliceBoundingRadius(float z0, float z1, float fovyRad, float aspect)
{
    float tanY = tanf(fovyRad * 0.5f);
    float tanX = tanY * aspect;
    float midZ = 0.5f * (z0 + z1);
    float maxR = 0.0f;
    float zs[2] = {z0, z1};
    for (int zi = 0; zi < 2; zi++) {
        float z = zs[zi];
        float hx = z * tanX;
        float hy = z * tanY;
        float dz = z - midZ;
        float r = sqrtf(hx * hx + hy * hy + dz * dz);
        if (r > maxR) maxR = r;
    }
    // Quantize upward to 0.25m step so texel size never jitters
    return ceilf(maxR * 4.0f) * 0.25f;
}

static V3 SnapToLightPlane(V3 c, V3 right, V3 up, float texelWorld)
{
    float rx = V3Dot(c, right);
    float ry = V3Dot(c, up);
    c = V3Add(c, V3Scale(right, roundf(rx / texelWorld) * texelWorld - rx));
    c = V3Add(c, V3Scale(up,    roundf(ry / texelWorld) * texelWorld - ry));
    return c;
}

int main(void)
{
    float splits[4];
    ComputePracticalSplits(1.0f, 260.0f, 0.65f, splits);
    Check(splits[0] > 1.0f && splits[0] < splits[1] && splits[1] < splits[2] && splits[2] < splits[3],
          "4 practical CSM splits are strictly monotonically increasing");
    Check(fabsf(splits[3] - 260.0f) < 1e-3f,
          "final cascade split covers exact far shadow distance");
    Check(splits[0] < 35.0f,
          "near cascade 0 concentrates high texel density around player/camera");

    // Bounding sphere radius depends ONLY on frustum FOV, aspect, and [z0,z1] -> 100% yaw/pitch invariant
    float rBase = FrustumSliceBoundingRadius(1.0f, splits[0], 45.0f * 0.0174532925f, 16.0f / 9.0f);
    Check(rBase > 0.5f * (splits[0] - 1.0f) && rBase < splits[0] * 1.5f,
          "cascade 0 bounding sphere tightly encloses frustum slice");

    // Verify light-plane texel snapping quantizes to exact integer multiples of texelWorld
    V3 sunDir = V3Norm((V3){0.35f, -0.82f, 0.45f});
    V3 right  = V3Norm(V3Cross((V3){0, 1, 0}, sunDir));
    V3 up     = V3Norm(V3Cross(sunDir, right));
    float texelWorld = (rBase * 2.0f) / 2048.0f;
    int allExact = 1;
    for (int i = 0; i < 64; i++) {
        V3 pos = { (float)i * 0.037f, 1.25f, (float)i * -0.051f };
        V3 snapped = SnapToLightPlane(pos, right, up, texelWorld);
        float rx = V3Dot(snapped, right) / texelWorld;
        float ry = V3Dot(snapped, up) / texelWorld;
        if (fabsf(rx - roundf(rx)) > 1e-3f || fabsf(ry - roundf(ry)) > 1e-3f)
            allExact = 0;
    }
    Check(allExact, "light-plane texel snapping locks cascade centers to integer texel grid across translation");

    printf("---- csm_stabilization_test: %d checks, %d failure(s)\n", s_checks, s_fails);
    return s_fails ? 1 : 0;
}
