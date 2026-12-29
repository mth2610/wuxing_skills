// Exercise the actual Surface Burn pool and terrain sampling without a GPU.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "core/composition/fire/surface_burn.h"

static int queries, snapshots, depths, released, ticks;
static void ParticleManager_ClearSurfaceOverlay(int owner) { released = owner; }
static float Clamp(float v, float lo, float hi) { return fminf(fmaxf(v, lo), hi); }
static float MapManager_GetGroundHeightAt(float x, float z)
{
    ++queries;
    return 0.35f * x + 0.11f * z;
}
static void SceneTargets_RequestSceneSnapshot(void) { ++snapshots; }
static void SceneTargets_RequestFullResolutionDepth(void) { ++depths; }
#include "core/composition/fire/surface_burn_field.inl"

static void Burn_EmitGuided(SurfaceBurn *b, float dt)
{
    assert(dt > 0 && dt <= 0.066f && b->id > 0);
    ++ticks;
}

static int birthsInTwoSeconds(int hz)
{
    BurnSite s = {.arrival = 0.47f, .phase = 0.28f};
    int births = 0;
    for (int i = 1; i <= 2 * hz; ++i) {
        float t = (float)i / hz;
        births += Burn_SiteBirths(&s, t, 1.0f / hz, 6.2f);
        if (t <= s.arrival) assert(births == 0);
        assert(s.credit >= 0.0f && s.credit < 1.0f);
    }
    return births;
}

int main(void)
{
    int slow = birthsInTwoSeconds(30), fast = birthsInTwoSeconds(144);
    assert(slow > 0 && slow - fast <= 1 && fast - slow <= 1);
    VFX_SurfaceBurnConfig cfg = VFX_SurfaceBurn_DefaultConfig();
    VFX_ParamDef controls[16];
    int n = VFX_SurfaceBurn_GetParams(&cfg, controls, 16);
    assert(n == 10 && controls[0].enumCount == VFX_SURFACE_BURN_MODE_COUNT);
    assert(VFX_SurfaceBurn_GetParams(&cfg, controls, 2) == 2);
    assert(VFX_SurfaceBurn_GetParams(&cfg, NULL, 16) == 0);
    assert(cfg.climbHeight > 1.8f && cfg.climbSpeed > 0);
    assert(!VC_SurfaceBurn_GetActiveCount());
    cfg.seed = 11;
    Vector3 a = {2,0,-3}, b = {5,0,1};
    int radial = VFX_ComposeSurfaceBurnRadial(a, 2.0f, &cfg);
    assert(radial > 0 && VC_SurfaceBurn_GetActiveCount() == 1);
    assert(snapshots == 1 && depths == 1);
    SurfaceBurn *disc = &s_burns[0];
    assert(disc->count && disc->count <= VC_BURN_SITES && disc->length == 0);
    assert(queries == 16 + disc->count);
    for (int i = 0; i < disc->count; ++i) {
        BurnSite s = disc->sites[i];
        float r = hypotf(s.base.x - a.x, s.base.z - a.z);
        assert(r < 2.0f && fabsf(s.arrival - cfg.spreadDuration * r / 2.0f) < 0.001f);
    }
    int firstQueries = queries;
    VC_SurfaceBurn_Update(0.1f);
    assert(queries == firstQueries && snapshots == 2 && depths == 2 && ticks == 1);
    // A fixed seed must reproduce the flame layout regardless of cast handle.
    int repeat = VFX_ComposeSurfaceBurnRadial(a, 2.0f, &cfg);
    assert(s_burns[1].count == disc->count);
    for (int i = 0; i < disc->count; ++i) {
        BurnSite p = disc->sites[i], q = s_burns[1].sites[i];
        assert(p.base.x == q.base.x && p.base.z == q.base.z);
        assert(p.phase == q.phase && p.scale == q.scale && p.arrival == q.arrival);
    }
    VFX_KillSurfaceBurn(repeat);
    assert(released == repeat);
    VFX_SurfaceBurnConfig coals = cfg;
    coals.flameHeight = 0.0f;
    firstQueries = queries;
    int charOnly = VFX_ComposeSurfaceBurnPath(a, b, 0.75f, &coals);
    assert(charOnly > 0 && s_burns[1].count == 0 && queries == firstQueries + 16);
    VC_SurfaceBurn_Update(0.05f);
    assert(ticks == 2);
    VFX_KillSurfaceBurn(charOnly);
    cfg.climbHeight = 0;
    int lane = VFX_ComposeSurfaceBurnPath(a, b, 0.75f, &cfg);
    SurfaceBurn *path = &s_burns[1];
    assert(lane != radial && path->cfg.climbHeight == 0 && path->minY < path->maxY);
    assert(path->length == 5.0f && path->center.x == 3.5f && path->center.z == -1.0f);
    assert(path->sites[0].arrival < path->sites[path->count-1].arrival);
    for (int i = 0; i < path->count; ++i) {
        Vector3 p = path->sites[i].base;
        float u = 0.6f * (p.x - a.x) + 0.8f * (p.z - a.z);
        float v = 0.6f * (p.z - a.z) - 0.8f * (p.x - a.x);
        assert(u >= 0 && u <= 5.0f && fabsf(v) <= 0.75f);
        assert(fabsf(p.y - (0.35f * p.x + 0.11f * p.z)) < 1e-5f);
    }
    VFX_KillSurfaceBurn(lane);
    assert(VC_SurfaceBurn_GetActiveCount() == 1);
    VFX_ComposeSurfaceBurnPath(a, a, 0.5f, &cfg);
    assert(path->length == 0 && isfinite(path->axisU.x) && path->width == 0.5f);
    // Two slots are active. Fill the pool, then evict the oldest once.
    for (int i = 0; i < VC_BURN_CAPACITY - 1; ++i) VFX_ComposeSurfaceBurn(&cfg);
    assert(released == radial);
    VFX_KillSurfaceBurn(radial);
    assert(VC_SurfaceBurn_GetActiveCount() == VC_BURN_CAPACITY);
    int prior = snapshots;
    VC_SurfaceBurn_Update(30.0f);
    assert(!VC_SurfaceBurn_GetActiveCount() && snapshots == prior && depths == prior);
    cfg.source.x = NAN;
    assert(VFX_ComposeSurfaceBurn(&cfg) < 0);
    VFX_ComposeSurfaceBurn(NULL);
    VFX_SurfaceBurn_KillAll();
    assert(!VC_SurfaceBurn_GetActiveCount());
    puts("Surface Burn radial, path, projection, terrain and pool checks passed");
    return 0;
}
