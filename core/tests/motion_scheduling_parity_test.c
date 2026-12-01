/* P0 Simulation Scheduling & Swept Pressure-Wave Parity Test.
 * Verifies:
 *  1. Thin spherical pressure wave swept integration: zero tunneling at 30/60/120 Hz
 *     and timestep-invariant total impulse.
 *  2. Unified startDelaySec + 1-frame expiry grace window for pressure waves.
 *  3. TimeFX_SetStep: pause freezes TimeFX_Elapsed(), slow-mo scales it, unscaledSimDt preserved.
 *  4. Wind_Reset() clears vorticles/guiding gust and restores default macro wind.
 */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "raylib.h"
static Vector3 Vector3Add(Vector3 a, Vector3 b) { return (Vector3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x,a.y-b.y,a.z-b.z}; }
static Vector3 Vector3Scale(Vector3 a, float s) { return (Vector3){a.x*s,a.y*s,a.z*s}; }
static float Vector3DotProduct(Vector3 a, Vector3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static float Vector3LengthSqr(Vector3 a) { return a.x*a.x+a.y*a.y+a.z*a.z; }
static float Vector3Length(Vector3 a) { return sqrtf(Vector3LengthSqr(a)); }
static Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static Vector3 Vector3Normalize(Vector3 v) {
    float l = Vector3Length(v); return l > 0.0f ? Vector3Scale(v, 1.0f / l) : (Vector3){0};
}
static void DrawLine3D(Vector3 a, Vector3 b, Color c) { (void)a; (void)b; (void)c; }
static void DrawSphereWires(Vector3 c, float r, int rings, int slices, Color col) {
    (void)c; (void)r; (void)rings; (void)slices; (void)col;
}
#define TraceLog(...) ((void)0)
#include "core/time_fx.c"
#include "core/force_field.c"
#include "environment/wind/wind_system.c"
#include "core/motion/motion_fields.c"

static int s_failed = 0;
#define CHECK(c, m) do { printf("[%s] %s\n", (c) ? "PASS" : "FAIL", m); if (!(c)) s_failed++; } while (0)

static float IntegrateSphericalWaveImpulse(float hz) {
    MotionFields_Reset();
    /* Thin fast wave: 40 m/s, halfWidth 0.35 m -> at 30 Hz advances 1.33 m/frame (> 2*halfWidth!). */
    MotionFieldHandle h = MotionFields_SpawnPressureWave(
        (Vector3){0, 0, 0}, 40.0f, 0.35f, 100.0f, 0.0f, 0.5f, 0.0f, 0.0f, MOTION_RECEIVER_PARTICLE);
    if (!h) return -1.0f;
    float dt = 1.0f / hz;
    BodyPhysicalProperties body = BodyPhysicalProperties_Sphere(0.05f, 1000.0f, 0.47f);
    MediumProperties medium = { .densityKgM3 = 1.225f };
    ReceiverConstraints constraints = { .mode = RECEIVER_FREE, .permittedAxes = {1, 1, 1} };
    Vector3 probe = { 5.0f, 0.0f, 0.0f };
    float impulse = 0.0f;
    int steps = (int)lroundf(0.45f * hz);
    for (int i = 0; i < steps; i++) {
        MotionFields_Update(dt);
        FieldSample s = {0};
        MotionFields_SampleSpatialBodyAtOffset(probe, (Vector3){0}, &body, &medium, &constraints,
                                               dt, -dt, MOTION_RECEIVER_PARTICLE, NULL, &s);
        impulse += s.forceNewtons.x * dt;
    }
    return impulse;
}

int main(void) {
    Wind_Init();

    /* 1. Swept spherical pressure wave: exact impulse = peakForce * halfWidth / speed = 100 * 0.35 / 40 = 0.875 N*s */
    float imp30  = IntegrateSphericalWaveImpulse(30.0f);
    float imp60  = IntegrateSphericalWaveImpulse(60.0f);
    float imp120 = IntegrateSphericalWaveImpulse(120.0f);
    printf("Spherical swept wave impulse: 30Hz=%.5f 60Hz=%.5f 120Hz=%.5f (exact=0.87500)\n",
           imp30, imp60, imp120);
    CHECK(fabsf(imp30  - 0.875f) < 0.002f, "Thin spherical wave does not tunnel at 30 Hz");
    CHECK(fabsf(imp60  - 0.875f) < 0.002f, "Thin spherical wave exact impulse at 60 Hz");
    CHECK(fabsf(imp120 - 0.875f) < 0.002f, "Thin spherical wave exact impulse at 120 Hz");
    CHECK(fabsf(imp30 - imp120)  < 0.002f, "Spherical wave impulse is timestep-invariant (30 vs 120 Hz)");

    /* 2. Expiry grace frame: short wave lasting 1 frame still delivers impulse before deletion */
    MotionFields_Reset();
    MotionFieldHandle shortH = MotionFields_SpawnPressureWave(
        (Vector3){0, 0, 0}, 20.0f, 0.25f, 80.0f, 0.0f, 0.02f, 0.0f, 0.0f, MOTION_RECEIVER_PARTICLE);
    MotionFields_Update(0.025f); /* age=0.025 >= duration=0.02, previousAge=0 < 0.02 -> grace tick! */
    CHECK(!MotionFields_IsAlive(shortH), "Expired pressure wave reports IsAlive == false");
    BodyPhysicalProperties body = BodyPhysicalProperties_Sphere(0.05f, 1000.0f, 0.47f);
    MediumProperties medium = { .densityKgM3 = 1.225f };
    ReceiverConstraints constraints = { .mode = RECEIVER_FREE, .permittedAxes = {1, 1, 1} };
    FieldSample graceSample = {0};
    MotionFields_SampleSpatialBodyAtOffset((Vector3){0.2f, 0, 0}, (Vector3){0}, &body, &medium, &constraints,
                                           0.025f, -0.025f, MOTION_RECEIVER_PARTICLE, NULL, &graceSample);
    CHECK(graceSample.forceNewtons.x > 0.0f, "Grace tick delivers final-interval pressure wave impulse");
    MotionFields_Update(0.025f); /* Next tick removes it */
    FieldSample goneSample = {0};
    MotionFields_SampleSpatialBodyAtOffset((Vector3){0.2f, 0, 0}, (Vector3){0}, &body, &medium, &constraints,
                                           0.025f, -0.025f, MOTION_RECEIVER_PARTICLE, NULL, &goneSample);
    CHECK(goneSample.forceNewtons.x == 0.0f, "Pressure wave cleanly deleted after grace tick");

    /* 3. TimeFX_SetStep pause & slow-mo clock semantics */
    float t0 = TimeFX_Elapsed();
    TimeFX_SetStep(1.0f / 60.0f, 0.0f, 0.0f); /* paused */
    CHECK(TimeFX_Elapsed() == t0, "TimeFX_Elapsed freezes when paused");
    CHECK(TimeFX_UnscaledSimDelta() == 0.0f && TimeFX_SimDelta() == 0.0f, "Paused sim deltas are zero");
    TimeFX_SetStep(1.0f / 60.0f, 1.0f / 60.0f, (1.0f / 60.0f) * 0.1f); /* slow-mo */
    CHECK(fabsf((TimeFX_Elapsed() - t0) - (1.0f / 600.0f)) < 1e-6f, "TimeFX_Elapsed scales during slow-mo");
    CHECK(fabsf(TimeFX_UnscaledSimDelta() - (1.0f / 60.0f)) < 1e-6f, "UnscaledSimDelta stays unscaled during slow-mo");

    /* 4. Wind_Reset clears vorticles & restores default macro wind */
    WindMacroConfig storm = { .baseDirection = {12.0f, 0.0f, -8.0f}, .gustAmplitude = 9.0f, .noiseScale = 0.2f, .noiseSpeed = 2.0f };
    Wind_SetMacro(&storm);
    Wind_SpawnRadialBlast((Vector3){0, 0, 0}, 5.0f, 10.0f, 2.0f);
    CHECK(Wind_GetActiveCount() == 1, "Wind vorticle spawned");
    Wind_Reset();
    CHECK(Wind_GetActiveCount() == 0, "Wind_Reset clears active vorticles");
    CHECK(fabsf(Wind_GetMacro().baseDirection.x - 1.5f) < 1e-4f, "Wind_Reset restores default macro wind");

    printf("motion_scheduling_parity_test: %s\n", s_failed ? "FAIL" : "PASS");
    return s_failed ? 1 : 0;
}
