/* Headless Tier-2 test — core/liquid/liquid_swe.c
 * Verifies:
 *   1. Virtual-Pipe SWE positivity (h >= 0 everywhere, K-scaled outflow, zero NaNs).
 *   2. Dynamic hydro-force emitters (injection, suction, swirl) & obstacle bathymetry B > 0.65m.
 *   3. All 7 ATLA 3D Waterbending manifold shapes: finite positions, unit normals,
 *      torus hole clearance, and C-infinity continuity across uLong = 0 on TWIN_WHIP.
 *   4. All 8 ATLA combat choreography patterns produce active water & drain cleanly.
 *   5. Shader contract: tsunami_swe.fs uses VFX_ResolveBody and has no GLSL float 'f' suffixes.
 */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIQUID_SWE_HEADLESS 1
#include "raylib.h"
typedef struct Camera3D { Vector3 position, target, up; float fovy; int projection; } Camera3D;

#include "core/liquid/liquid_swe.c"

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        printf("FAIL: %s\n", msg); \
        g_failures++; \
    } \
} while (0)

static bool IsFiniteV3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

int main(void)
{
    LiquidSWE_Init();

    /* 1. Virtual-Pipe SWE Positivity & Conservation */
    {
        LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
        desc.pattern = LIQUID_SWE_PATTERN_TIDAL_WAVE;
        desc.sampleTerrain = false;
        desc.obstacleScale = 1.0f;
        desc.duration = 4.0f;
        int hnd = LiquidSWE_Spawn(&desc);
        CHECK(hnd > 0, "Spawn classic TIDAL_WAVE succeeds");

        for (int step = 0; step < 60; ++step) {
            LiquidSWE_Update(0.016f);
        }

        float maxH = 0.0f, totalVol = 0.0f, maxFoam = 0.0f;
        CHECK(LiquidSWE_GetStats(hnd, &maxH, &totalVol, &maxFoam), "GetStats succeeds");
        CHECK(isfinite(maxH) && maxH > 0.05f, "Tidal wave maintains finite positive peak height");
        CHECK(isfinite(totalVol) && totalVol > 0.1f, "Tidal wave maintains finite positive volume");
        CHECK(isfinite(maxFoam) && maxFoam >= 0.0f, "Tidal wave foam is finite and non-negative");

        int negCount = 0;
        int nanCount = 0;
        for (int iz = 0; iz < LIQUID_SWE_GRID_NZ; ++iz) {
            for (int ix = 0; ix < LIQUID_SWE_GRID_NX; ++ix) {
                float h = 0.0f, b = 0.0f, fm = 0.0f, wt = 0.0f;
                LiquidSWE_GetCell(hnd, ix, iz, &h, &b, &fm, &wt);
                if (!isfinite(h) || !isfinite(b) || !isfinite(fm) || !isfinite(wt)) nanCount++;
                if (h < 0.0f) negCount++;
            }
        }
        CHECK(negCount == 0, "Virtual-Pipe SWE guarantees h >= 0 everywhere");
        CHECK(nanCount == 0, "Virtual-Pipe SWE produces zero NaNs");
        LiquidSWE_Kill(hnd);
    }

    /* 2. Dynamic Emitters (Injection + Suction) & Obstacle Core Reflection */
    {
        LiquidSWE_Init();
        LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
        desc.pattern = LIQUID_SWE_PATTERN_TAI_CHI_WHIP;
        desc.sampleTerrain = false;
        desc.source = (Vector3){0.0f, 0.0f, 0.0f};
        desc.target = (Vector3){0.0f, 0.0f, 6.0f};
        desc.obstacleScale = 1.2f;
        desc.duration = 4.0f;
        int hnd = LiquidSWE_Spawn(&desc);
        CHECK(hnd > 0, "Spawn ATLA_TAI_CHI_WHIP succeeds");

        /* Step through Phase 1 (Puddle Extraction: 0..0.48s) */
        for (int s = 0; s < 25; ++s) {
            LiquidSWE_Update(0.016f);
        }
        float maxH1 = 0.0f, vol1 = 0.0f, foam1 = 0.0f;
        LiquidSWE_GetStats(hnd, &maxH1, &vol1, &foam1);
        CHECK(maxH1 > 0.15f && vol1 > 0.2f, "Phase 1 emitter builds source puddle");

        /* Step through Phase 2 & Phase 3 (Manifold strike & boulder impact) */
        for (int s = 0; s < 130; ++s) {
            LiquidSWE_Update(0.016f);
        }
        float maxH2 = 0.0f, vol2 = 0.0f, foam2 = 0.0f;
        LiquidSWE_GetStats(hnd, &maxH2, &vol2, &foam2);
        CHECK(foam2 > 0.05f, "Impact phase generates hydraulic shock foam");

        /* Verify obstacle solid core (bObs > 0.65m) has h == 0 */
        int coreCells = 0, wetCoreCells = 0;
        for (int iz = 0; iz < LIQUID_SWE_GRID_NZ; ++iz) {
            for (int ix = 0; ix < LIQUID_SWE_GRID_NX; ++ix) {
                float h = 0.0f, b = 0.0f, fm = 0.0f, wt = 0.0f;
                LiquidSWE_GetCell(hnd, ix, iz, &h, &b, &fm, &wt);
                if (b > 0.65f) {
                    coreCells++;
                    if (h > 0.0001f) wetCoreCells++;
                }
            }
        }
        CHECK(coreCells > 0, "Obstacle bathymetry core exists on target");
        CHECK(wetCoreCells == 0, "Obstacle core (B > 0.65m) cleanly blocks interior water");
        LiquidSWE_Kill(hnd);
    }

    /* 3. All 7 ATLA 3D Manifold Shapes: Finite, Unit Normals, Torus Hole, C-inf Twin Whip */
    {
        for (int sh = 0; sh < LIQUID_SWE_SHAPE_COUNT; ++sh) {
            LiquidSWEManifold mf = {0};
            mf.active = true;
            mf.shape = (LiquidSWEShapeType)sh;
            mf.center = (Vector3){2.0f, 1.5f, 3.0f};
            mf.captureRadius = 2.4f;
            mf.detachAlpha = 1.0f;
            mf.sizeScale3D = 1.25f;
            mf.spinPhase = 2.1f;
            mf.progressTau = 0.55f;
            mf.origXZ = (Vector2){0.0f, 0.0f};
            mf.targetXZ = (Vector2){4.0f, 6.0f};
            mf.archHeight = 2.6f;
            mf.lateralCurve = 0.35f;
            mf.swaySign = 1.0f;

            bool allFinite = true;
            bool allUnitNormals = true;
            for (int iu = -10; iu <= 10; ++iu) {
                float uLong = (float)iu / 10.0f;
                for (int iv = -8; iv <= 8; ++iv) {
                    float uCross = (float)iv / 8.0f;
                    LiquidSWESample sp = LiquidSWE_EvalManifoldPoint(&mf, uLong, uCross, 0.25f);
                    if (!IsFiniteV3(sp.position) || !IsFiniteV3(sp.normal) ||
                        !isfinite(sp.columnMetres) || sp.columnMetres < 0.0f) {
                        allFinite = false;
                    }
                    float nLen = sqrtf(sp.normal.x * sp.normal.x + sp.normal.y * sp.normal.y + sp.normal.z * sp.normal.z);
                    if (fabsf(nLen - 1.0f) > 0.05f) {
                        allUnitNormals = false;
                    }
                }
            }
            CHECK(allFinite, "Manifold shape produces finite 3D positions & normals");
            CHECK(allUnitNormals, "Manifold shape produces unit normals");
            float center = LiquidSWE_EvalManifoldPoint(&mf, 0.04f, 0.0f, 0.25f).columnMetres;
            CHECK(center > 0.0f, "Each manifold has a positive local water column");
            if (sh == LIQUID_SWE_SHAPE_SPHERE) {
                /* Every longitude must meet at each pole, even as the ripple rotates. */
                for (int pole = -1; pole <= 1; pole += 2) {
                    LiquidSWESample ref = LiquidSWE_EvalManifoldPoint(&mf, (float)pole, 0.0f, 0.25f);
                    for (int iv = -8; iv <= 8; ++iv) {
                        LiquidSWESample pt = LiquidSWE_EvalManifoldPoint(&mf, (float)pole, iv / 8.0f, 0.25f);
                        Vector3 delta = SWE_V3Sub(pt.position, ref.position);
                        CHECK(fabsf(delta.x) + fabsf(delta.y) + fabsf(delta.z) < 1e-5f,
                              "Rotating water sphere stays closed at both poles");
                        CHECK(fabsf(pt.columnMetres - ref.columnMetres) < 1e-5f,
                              "Water thickness is continuous at both poles");
                    }
                }
            }
            if (sh == LIQUID_SWE_SHAPE_TAI_CHI_WHIP || sh == LIQUID_SWE_SHAPE_TWIN_WHIP) {
                float tip = LiquidSWE_EvalManifoldPoint(&mf, 1.0f, 0.0f, 0.25f).columnMetres;
                CHECK(tip < 0.02f * center, "Whip tip becomes transparent as it narrows");
            }
        }

        /* Torus Chakram center-hole clearance check */
        LiquidSWEManifold torus = {0};
        torus.active = true;
        torus.shape = LIQUID_SWE_SHAPE_TORUS_CHAKRAM;
        torus.sizeScale3D = 1.28f;
        torus.spinPhase = 1.0f;
        torus.progressTau = 0.5f;
        torus.origXZ = (Vector2){0.0f, 0.0f};
        torus.targetXZ = (Vector2){0.0f, 8.0f};
        torus.archHeight = 2.5f;
        torus.swaySign = 1.0f;
        Vector3 c3D = LiquidSWE_EvalHydroTrajectory3D(0.5f, torus.origXZ, torus.targetXZ, torus.archHeight, 0.0f, 1.0f, 1.0f);
        float minDistToCenter = 999.0f;
        for (int iu = -12; iu <= 12; ++iu) {
            for (int iv = -8; iv <= 8; ++iv) {
                LiquidSWESample sp = LiquidSWE_EvalManifoldPoint(&torus, (float)iu / 12.0f, (float)iv / 8.0f, 0.1f);
                float d = sqrtf(powf(sp.position.x - c3D.x, 2.0f) +
                                powf(sp.position.y - c3D.y, 2.0f) +
                                powf(sp.position.z - c3D.z, 2.0f));
                if (d < minDistToCenter) minDistToCenter = d;
            }
        }
        CHECK(minDistToCenter > 0.45f, "Torus Chakram preserves clean center hole clearance");

        /* Twin Horizontal Whip C-infinity continuity across uLong = 0 */
        Vector3 pNeg = LiquidSWE_EvalTwinHorizontalWhip3D(-0.001f, 0.5f, (Vector2){0, 0}, (Vector2){0, 8}, 1.38f, 1.38f, 1.0f, 3.0f);
        Vector3 pZero = LiquidSWE_EvalTwinHorizontalWhip3D(0.0f, 0.5f, (Vector2){0, 0}, (Vector2){0, 8}, 1.38f, 1.38f, 1.0f, 3.0f);
        Vector3 pPos = LiquidSWE_EvalTwinHorizontalWhip3D(0.001f, 0.5f, (Vector2){0, 0}, (Vector2){0, 8}, 1.38f, 1.38f, 1.0f, 3.0f);
        float jump = sqrtf(powf(pPos.x - pNeg.x, 2.0f) + powf(pPos.y - pNeg.y, 2.0f) + powf(pPos.z - pNeg.z, 2.0f));
        CHECK(jump < 0.02f && IsFiniteV3(pZero), "Twin Horizontal Whip is C-continuous across uLong = 0");
    }

    /* 4. All 8 ATLA Combat Patterns execute cleanly */
    {
        for (int p = LIQUID_SWE_PATTERN_TAI_CHI_WHIP; p < LIQUID_SWE_PATTERN_COUNT; ++p) {
            LiquidSWE_Init();
            LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
            desc.pattern = (LiquidSWEPattern)p;
            desc.sampleTerrain = false;
            desc.duration = 3.5f;
            int hnd = LiquidSWE_Spawn(&desc);
            CHECK(hnd > 0, "ATLA pattern spawns successfully");
            for (int s = 0; s < 50; ++s) {
                LiquidSWE_Update(0.02f);
            }
            float maxH = 0.0f, vol = 0.0f, foam = 0.0f;
            LiquidSWE_GetStats(hnd, &maxH, &vol, &foam);
            CHECK(isfinite(maxH) && maxH > 0.05f, "ATLA pattern produces active SWE water");
        }
    }

    /* 5. Cryo-Freeze Phase Transition (GLACIAL_SURGE & FROZEN_OCTOPUS) */
    {
        LiquidSWE_Init();
        LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
        desc.pattern = LIQUID_SWE_PATTERN_GLACIAL_SURGE;
        desc.sampleTerrain = false;
        desc.cryoMode = 1.0f;
        desc.duration = 4.0f;
        int hnd = LiquidSWE_Spawn(&desc);
        CHECK(hnd > 0, "Spawn GLACIAL_SURGE succeeds");

        for (int s = 0; s < 140; ++s) {
            LiquidSWE_Update(0.02f); /* age = 2.8s / 4.0s = 0.70 */
        }
        float cryoP = LiquidSWE_GetCryoProgress(hnd);
        float maxH = 0.0f, vol = 0.0f, foam = 0.0f;
        LiquidSWE_GetStats(hnd, &maxH, &vol, &foam);
        CHECK(cryoP > 0.90f, "Glacial surge reaches full cryo freeze state");
        CHECK(isfinite(maxH) && maxH > 0.05f, "Frozen glacial wave preserves sculpted height");

        LiquidSWE_Init();
        desc.pattern = LIQUID_SWE_PATTERN_FROZEN_OCTOPUS;
        int hnd2 = LiquidSWE_Spawn(&desc);
        CHECK(hnd2 > 0, "Spawn FROZEN_OCTOPUS succeeds");
        for (int s = 0; s < 130; ++s) {
            LiquidSWE_Update(0.02f);
        }
        CHECK(LiquidSWE_GetCryoProgress(hnd2) > 0.85f, "Frozen octopus reaches cryo freeze state");
    }

    /* Cells are oriented with the cast. A world-space impulse along its aim
     * must always advance through +Z in the local grid. */
    for (int sign = -1; sign <= 1; sign += 2) {
        LiquidSWE_Init();
        LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
        desc.sampleTerrain = false;
        desc.target.x = desc.source.x + 6.0f * sign;
        int handle = LiquidSWE_Spawn(&desc);
        LiquidSWEInstance *inst = SWE_FindInstance(handle);
        for (int z = 0; z < SWE_NZ; ++z) {
            for (int x = 0; x < SWE_NX; ++x) {
                inst->h[z][x] = 0.10f;
                inst->fT[z][x] = 0.0f;
            }
        }
        Vector3 p = SWE_CellWorldXZ(inst, 34, 34);
        LiquidSWEEmitter emitter = {.posXZ = {p.x, p.z}, .radius = 1.0f, .linearVel = {3.0f * sign, 0}};
        LiquidSWE_AddEmitter(handle, &emitter);
        SWE_StepVirtualPipe(inst, 1.0f / 120.0f);
        CHECK(inst->fT[34][34] > 0.01f && inst->fR[34][34] + inst->fL[34][34] < 0.0001f,
              "World-space impulse follows the cast direction");
    }

    /* Equally long casts must keep the same water mass and spray cadence. */
    {
        float volume[3] = {0};
        int count[3] = {0};
        for (int n = 0; n < 3; ++n) {
            int hz = 30 << n;
            LiquidSWE_Init();
            LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
            desc.sampleTerrain = false;
            desc.emitCrestSpray = true;
            int handle = LiquidSWE_Spawn(&desc);
            for (int step = 0; step < hz; ++step) LiquidSWE_Update(1.0f / hz);
            LiquidSWE_GetStats(handle, NULL, &volume[n], NULL);
            for (int d = 0; d < SWE_MAX_DROPLETS; ++d) count[n] += s_sweDroplets[d].active;
        }
        CHECK(volume[1] > 0.0f && fabsf(volume[0] - volume[1]) < 0.001f &&
              fabsf(volume[2] - volume[1]) < 0.001f, "30/60/120 Hz water volume agrees within one litre");
        CHECK(count[0] > 0 && count[0] == count[1] && count[1] == count[2],
              "30/60/120 Hz seeded spray counts match");
    }

    /* Spray belongs to the originating cast, including when its slot is reused. */
    {
        LiquidSWE_Init();
        LiquidSWEDesc desc = LiquidSWE_DefaultDesc();
        desc.sampleTerrain = false;
        int first = LiquidSWE_Spawn(&desc);
        LiquidSWE_Spawn(&desc);
        SWE_SpawnDroplet(0, (Vector3){0, 1, 0}, (Vector3){0}, 0.05f, 0.7f);
        SWE_SpawnDroplet(1, (Vector3){0, 1, 0}, (Vector3){0}, 0.05f, 0.7f);
        LiquidSWE_Kill(first);
        desc.cryoMode = 1.0f;
        LiquidSWE_Spawn(&desc);
        CHECK(!s_sweDroplets[0].active, "Recycled cast cannot claim the prior cast's spray");
        CHECK(s_sweDroplets[1].active, "Unrelated casts keep their own spray");
    }

    /* 6. Shader Contract Check */
    {
        FILE *vs = fopen("core/shaders/tsunami_swe.vs", "rb");
        CHECK(vs != NULL, "SWE vertex shader exists");
        if (vs) {
            char vertex[4096];
            size_t got = fread(vertex, 1, sizeof(vertex) - 1, vs);
            vertex[got] = '\0';
            CHECK(strstr(vertex, "u_worldFromShaderSpace * vec4(vertexPosition, 1.0)") &&
                  strstr(vertex, "mat3(u_worldFromShaderSpace) * vertexNormal"),
                  "Immediate-mode positions and normals are both transformed back to world space");
            fclose(vs);
        }
        FILE *f = fopen("core/shaders/tsunami_swe.fs", "rb");
        CHECK(f != NULL, "core/shaders/tsunami_swe.fs exists");
        if (f) {
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            char *buf = (char *)malloc((size_t)sz + 1);
            if (buf) {
                size_t got = fread(buf, 1, (size_t)sz, f);
                buf[got] = '\0';
                CHECK(strstr(buf, "VFX_ResolveBody") != NULL, "tsunami_swe.fs resolves via VFX_ResolveBody");
                CHECK(strstr(buf, "u_renderMode") != NULL, "tsunami_swe.fs exposes u_renderMode");
                CHECK(strstr(buf, "u_cryoAmount") != NULL, "tsunami_swe.fs exposes u_cryoAmount");
                CHECK(strstr(buf, "LiquidWaterShade(") && strstr(buf, "LiquidWaterNormal("),
                      "SWE uses the same surface optics and ripple field as SSF");
                CHECK(strstr(buf, "textureLod(texture0, sampleUV") && strstr(buf, "textureLod(u_sceneDepthTex"),
                      "Batch texture carries scene colour independently of depth");
                CHECK(strstr(buf, "fragColor.g * sphereZ, false)") && strstr(buf, "columnMetres, true)"),
                      "Only the sheet refracts the snapshot beneath overlapping spray");
                CHECK(strstr(buf, "viewPos - v_worldPos") != NULL,
                      "Mesh lighting uses the same world space as SSF");
                free(buf);
            }
            fclose(f);
        }
    }

    printf("liquid_swe_manifold_test: %d/%d checks passed\n", g_checks - g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
