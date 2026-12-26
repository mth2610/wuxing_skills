// Exercise the production evaluator against a sloped plane, without rendering.
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include "raylib.h"
typedef struct Camera3D { Vector3 position, target, up; float fovy; int projection; } Camera3D;
typedef Camera3D Camera;
typedef struct Model { int meshCount; } Model;
typedef struct Mesh { int unused; } Mesh;
typedef struct BoundingBox { Vector3 min, max; } BoundingBox;
typedef struct Image { void *data; int width, height, mipmaps, format; } Image;
typedef enum BlendMode { BLEND_ALPHA, BLEND_ADDITIVE, BLEND_ALPHA_PREMULTIPLY } BlendMode;
#define WHITE ((Color){255,255,255,255})
typedef struct Material { int unused; } Material;

#define PI 3.14159265358979323846f

static inline float Clamp(float x, float low, float high) { return fminf(fmaxf(x, low), high); }
static inline Vector3 Vector3Add(Vector3 a, Vector3 b) { return (Vector3){a.x+b.x, a.y+b.y, a.z+b.z}; }
static inline Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vector3 Vector3Scale(Vector3 a, float s) { return (Vector3){a.x*s, a.y*s, a.z*s}; }
static inline float Vector3DotProduct(Vector3 a, Vector3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static inline float Vector3LengthSqr(Vector3 a) { return Vector3DotProduct(a, a); }
static inline float Vector3Distance(Vector3 a, Vector3 b) { return sqrtf(Vector3LengthSqr(Vector3Subtract(a,b))); }
static inline Vector3 Vector3CrossProduct(Vector3 a, Vector3 b)
{
    return (Vector3){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static inline Vector3 Vector3Normalize(Vector3 a)
{
    float length = sqrtf(Vector3LengthSqr(a));
    return length > 0.0f ? Vector3Scale(a, 1.0f/length) : a;
}
#include "core/trails/trail_system.h"
#include "core/composition/visual_composer.h"
#include <stdio.h>
#include <assert.h>
static float Lerp(float a, float b, float t) { return a + t * (b-a); }
static Vector3 Vector3Lerp(Vector3 a, Vector3 b, float t) { return Vector3Add(a,Vector3Scale(Vector3Subtract(b,a),t)); }
float VFX_GroundHeightFromMap(float x, float z, void *unused)
{
    (void)unused;
    return 0.30f*z + 0.08f*x;
}
#include "core/composition/metal/vc_metal_ten_rings_motion.inl"

static void test_wake_history(void)
{
    Vector3 zero = {0};
    VC_TR_RingState rings[VC_TR_RING_COUNT] = {0};
    VC_TR_Wake wake;
    rings[0].heat = 1.0f;
    rings[0].radius = 0.20f;
    rings[0].normal = (Vector3){0,1,0};
    const int rates[] = {30, 60, 120, 144, 224, 240};
    for (size_t k = 0; k < sizeof(rates)/sizeof(rates[0]); ++k) {
        int fps = rates[k];
        VC_TR_History history = {0};
        for (int i = 0; i <= fps; ++i) {
            float age = (float)i/fps;
            rings[0].center = (Vector3){3.0f*age,0,0};
            TR_RecordFrame(&history, rings, zero, age);
            if (i == 0) assert(!TR_BuildWake(&history, rings, VFX_TEN_RINGS_MODE_GALE, 0, &wake));
        }
        assert(TR_BuildWake(&history, rings, VFX_TEN_RINGS_MODE_GALE, 0, &wake));
        assert(wake.count >= 2 && wake.count <= VC_TR_SAMPLES);
        assert(fabsf(wake.pts[0].x - (3.0f-rings[0].radius)) < 0.001f);
        assert(fabsf(wake.pts[0].x - wake.pts[wake.count-1].x - 3.0f*VC_TR_WAKE_SECONDS) < 0.001f);
        assert(wake.distance[0] == 0.0f && wake.distance[wake.count-1] == 1.0f);
        for (int i=1; i<wake.count; ++i) assert(wake.distance[i] > wake.distance[i-1]);
        // A second band at rest cannot inherit a moving neighbour's path.
        rings[1].heat = 1.0f;
        assert(!TR_BuildWake(&history, &rings[1], VFX_TEN_RINGS_MODE_GALE, 1, &wake));
        rings[0].center.x += 10.0f;
        TR_RecordFrame(&history, rings, zero, 1.016f);
        assert(!TR_BuildWake(&history, rings, VFX_TEN_RINGS_MODE_GALE, 0, &wake));
        TR_RecordFrame(&history, rings, (Vector3){10,0,0}, 1.032f);
        assert(history.count == 1);
    }
    // Axial travel with changing submillimetre drift and reversible normals
    // must keep the trail on the same side of the rim.
    VC_TR_History history = {0};
    Vector3 previous = zero;
    for (int i=0; i<30; ++i) {
        float sign = (i & 1) ? -1.0f : 1.0f;
        rings[0].normal = (Vector3){0,0,sign};
        rings[0].center = (Vector3){sign * 0.0001f,0,0.16f*i};
        TR_RecordFrame(&history, rings, zero, i/60.0f);
        if (!i) continue;
        assert(TR_BuildWake(&history, rings, VFX_TEN_RINGS_MODE_BARRAGE, 0, &wake));
        Vector3 offset = Vector3Subtract(wake.pts[0], rings[0].center);
        assert(fabsf(Vector3DotProduct(offset, rings[0].normal)) < 0.001f);
        assert(fabsf(Vector3LengthSqr(offset)-0.04f) < 0.0001f);
        if (i>1) assert(Vector3Distance(offset, previous) < 0.001f);
        previous = offset;
    }
}

static void test_guard(void)
{
    const Vector3 zero = {0}, forward = {0,0,1};
    VFX_TenRingsConfig cfg = {.mode=VFX_TEN_RINGS_MODE_AEGIS, .radiusScale=1.0f};
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    for (int frame = 20; frame <= 78; ++frame) {
        float t = frame * 0.01f;
        TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, t, t*2.2f, NULL, rings);
        int center = -1;
        for (int i = 0; i < VC_TR_RING_COUNT; ++i) {
            float orbit = hypotf(rings[i].center.x, rings[i].center.y - 1.06f);
            if (orbit < 0.001f) {
                assert(center == -1);
                center = i;
            }
            for (int k = 0; k < i; ++k) {
                float gap = Vector3Distance(rings[i].center, rings[k].center)
                          - rings[i].radius - rings[k].radius
                          - 0.52f*(rings[i].halfW + rings[k].halfW);
                assert(gap > 0.05f);
            }
        }
        assert(center >= 0);
        for (int i = 0; i < VC_TR_RING_COUNT; ++i) {
            if (i == center) continue;
            assert(rings[center].radius > rings[i].radius);
            assert(rings[center].center.z > rings[i].center.z);
        }
    }
}

static void test_punch_contacts(void)
{
    Vector3 zero = {0}, forward = {0,0,1};
    VC_TR_RingState rings[VC_TR_RING_COUNT], rest[VC_TR_RING_COUNT];
    VFX_TenRingsConfig cfg = {.mode=VFX_TEN_RINGS_MODE_FOREARM, .radiusScale=1.0f};
    TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, 0, 0, NULL, rest);
    for (int beat = 0; beat < 2; ++beat) {
        float age = beat ? 0.52f : 0.18f;
        TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, age/0.72f, age, NULL, rings);
        for (int i = 0; i < VC_TR_SHOTS; ++i) {
            int left = i + VC_TR_SHOTS;
            float drive = rings[i].center.z - rest[i].center.z;
            float brace = rest[left].center.z - rings[left].center.z;
            assert(drive > brace && brace > 0.0f);
            assert(rings[i].heat > 0.85f && rings[left].heat < 0.30f);
        }
    }
}

static void test_projectile_recall(void)
{
    Vector3 zero = {0}, forward = {0,0,1};
    VC_TR_RingState rings[VC_TR_RING_COUNT], rest[VC_TR_RING_COUNT];
    VFX_TenRingsConfig cfg = {.mode=VFX_TEN_RINGS_MODE_BARRAGE, .range=8.5f, .radiusScale=1.0f};
    VC_TR_Shot shots[VC_TR_SHOTS] = {0};
    TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, 0, 0, NULL, rest);
    for (int j = 0; j < VC_TR_SHOTS; ++j) {
        float age = 0.19f + 0.14f*j;
        shots[j] = (VC_TR_Shot){.tracked=true, .pos={1.5f, 1.0f, 2.9f}, .tangent=forward};
        int a = VC_TR_SHOTS - 1 - j, b = a + VC_TR_SHOTS;
        for (int frame = 0; frame < 3; ++frame) {
            if (frame == 1) {
                shots[j].returnStart = age;
                shots[j].returning = true;
            }
            if (frame == 2) age += 0.30f;
            TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, age/1.5f, age, shots, rings);
            if (frame < 2) {
                Vector3 center = Vector3Lerp(rings[a].center, rings[b].center, 0.5f);
                assert(Vector3Distance(center, shots[j].pos) < 0.001f);
                assert((rings[a].center.z > rings[b].center.z) == (j & 1));
            } else {
                assert(Vector3Distance(rings[a].center, rest[a].center) < 0.001f);
                assert(Vector3Distance(rings[b].center, rest[b].center) < 0.001f);
            }
        }
    }
}

static void test_gale_gyro_clearance(void)
{
    const Vector3 zero = {0}, forward = {0,0,1};
    VFX_TenRingsConfig cfg = {.mode=VFX_TEN_RINGS_MODE_GALE, .radiusScale=1.0f, .duration=2.0f};
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    bool sawOppositeTilts = false;
    for (int frame = 20; frame <= 74; ++frame) {
        float t = frame * 0.01f;
        TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, t, t * cfg.duration, NULL, rings);
        float maxYRight = -10.0f, minYRight = 10.0f;
        for (int i = 0; i < VC_TR_SHOTS; ++i) {
            maxYRight = fmaxf(maxYRight, rings[i].center.y);
            minYRight = fminf(minYRight, rings[i].center.y);
        }
        if (maxYRight - minYRight > 0.35f) sawOppositeTilts = true;
        for (int i = 0; i < VC_TR_RING_COUNT; ++i) {
            assert(fabsf(rings[i].spin) > 0.5f);
            for (int k = 0; k < i; ++k) {
                float gap = Vector3Distance(rings[i].center, rings[k].center)
                          - rings[i].radius - rings[k].radius
                          - 0.52f * (rings[i].halfW + rings[k].halfW);
                assert(gap > 0.02f);
            }
        }
    }
    assert(sawOppositeTilts);
}

static void test_slam_concentric_cascade(void)
{
    const Vector3 zero = {0}, forward = {0,0,1};
    VFX_TenRingsConfig cfg = {.mode=VFX_TEN_RINGS_MODE_SLAM, .radiusScale=1.0f, .duration=1.30f};
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, 0.615f, 0.615f * cfg.duration, NULL, rings);
    assert(rings[9].radius > rings[0].radius + 0.55f);
    assert(fabsf(rings[9].spin) > 1.0f);
}

int main(void)
{
    VC_TR_RingState rings[10], start[10];
    Vector3 zero = {0}, forward = {0,0,1};
    int issues = 0;
    test_punch_contacts();
    test_guard();
    test_gale_gyro_clearance();
    test_slam_concentric_cascade();
    test_wake_history();
    test_projectile_recall();
    for (int mode = 0; mode < VFX_TEN_RINGS_MODE_COUNT; ++mode) {
        VFX_TenRingsConfig cfg = {.mode=mode,.range=5.4f,.radiusScale=1.0f,.duration=1.5f};
        float maxStep = 0, err = 0;
        for (int frame = 0; frame <= 1000; ++frame) {
            float t = frame * .001f;
            VC_TR_RingState prev[10];
            if (frame) memcpy(prev, rings, sizeof(rings));
            TR_EvalRings(&cfg, zero, forward, false, zero, zero, zero, zero, t, t*cfg.duration, NULL, rings);
            if (!frame) memcpy(start, rings, sizeof(rings));
            for (int i=0; i<10; ++i) {
                if (frame) maxStep = fmaxf(maxStep, Vector3Distance(prev[i].center, rings[i].center));
                if (frame == 1000) {
                    err = fmaxf(err, Vector3Distance(start[i].center, rings[i].center));
                    assert(fabsf(rings[i].spin) < 0.001f);
                }
                assert(isfinite(rings[i].spin));
                assert(rings[i].heat >= 0 && rings[i].heat <= 1.001f);
                assert(rings[i].radius > rings[i].halfW && rings[i].halfW > 0);
                assert(fabsf(Vector3LengthSqr(rings[i].normal)-1) < .001f);
            }
            if (frame==500 && mode==VFX_TEN_RINGS_MODE_SLAM) {
                Vector3 slope = Vector3Normalize((Vector3){-0.08f,1,-0.30f});
                Vector3 delta = Vector3Subtract(rings[0].center, (Vector3){0,0.33f,1.1f});
                assert(fabsf(Vector3DotProduct(slope, rings[0].normal)) > 0.999f);
                float clearance = Vector3DotProduct(slope, delta) - rings[0].halfW;
                if (clearance < 0 || clearance > .05f) { ++issues; printf("Slam clearance %.3f\n", clearance); }
            }
            if (frame==500 && mode==VFX_TEN_RINGS_MODE_WHIP) {
                float a = PI * (.5f + 2.85f);
                if (fabsf(rings[9].center.x-5.4f*cosf(a)) > .02f || fabsf(rings[9].center.z-5.4f*sinf(a))>.02f)
                    { ++issues; printf("Whip tip missed\n"); }
                /* Interior mid-ring must curve off the straight ruler chord toward the tip. */
                Vector3 chord = Vector3Normalize((Vector3){rings[9].center.x, 0.0f, rings[9].center.z});
                Vector3 mid = (Vector3){rings[4].center.x, 0.0f, rings[4].center.z};
                float offChord = fabsf(mid.x * (-chord.z) + mid.z * chord.x);
                assert(offChord > 0.35f);
            }
        }
        if (maxStep > .15f || err > .001f) {
            ++issues;
            printf("mode %d: step %.3f m, handoff %.3f m\n", mode, maxStep, err);
        }
    }
    return issues != 0;
}
