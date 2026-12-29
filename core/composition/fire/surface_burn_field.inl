// Fixed-size cast data. Sample terrain once, then evaluate propagation
// analytically on the visible scene surface in surface_burn.fs.
#include "surface_burn.h"
#include <limits.h>
#include <math.h>

#define VC_BURN_CAPACITY 8
#define VC_BURN_SITES 88

typedef struct {
    Vector3 base;
    float arrival, phase, scale, credit;
} BurnSite;

typedef struct {
    int id;
    VFX_SurfaceBurnConfig cfg;
    Vector3 center, axisU, axisV;
    float time, length, halfU, halfV, width, minY, maxY;
    float heights[4][4];
    float phase;
    unsigned int sequence;
    int count;
    BurnSite sites[VC_BURN_SITES];
} SurfaceBurn;

static void Burn_EmitGuided(SurfaceBurn *b, float dt);

static void Burn_Release(SurfaceBurn *b)
{
    if (b->id) ParticleManager_ClearSurfaceOverlay(b->id);
    b->id = 0;
}

static SurfaceBurn s_burns[VC_BURN_CAPACITY];
static int s_burnNext = 1;
static const char *const s_burnModes[] = {"RADIAL", "PATH (A -> B)"};

VFX_SurfaceBurnConfig VFX_SurfaceBurn_DefaultConfig(void)
{
    return (VFX_SurfaceBurnConfig){
        .mode = VFX_SURFACE_BURN_MODE_RADIAL,
        .source = {6.0f, 0.0f, 4.4f}, .target = {11.5f, 0.0f, 4.4f},
        .radius = 3.1f, .pathWidth = 1.05f,
        .spreadDuration = 1.10f, .holdDuration = 2.7f, .fadeDuration = 1.4f,
        .climbHeight = 2.25f, .climbSpeed = 1.65f, .intensity = 1.0f, .flameHeight = 0.72f
    };
}

VFX_SurfaceBurnConfig *VFX_SurfaceBurn_GetLiveConfig(void)
{
    static VFX_SurfaceBurnConfig cfg;
    static bool initialized;
    if (!initialized) {
        cfg = VFX_SurfaceBurn_DefaultConfig();
        initialized = true;
    }
    return &cfg;
}

const char *VFX_SurfaceBurnMode_Name(VFX_SurfaceBurnMode mode)
{
    return s_burnModes[mode == VFX_SURFACE_BURN_MODE_PATH_AB];
}

int VFX_SurfaceBurn_GetParams(VFX_SurfaceBurnConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!out || !cfg || max < 1) return 0;
    out[0] = (VFX_ParamDef){.name="Mode", .group="Surface Burn", .type=VFX_PARAM_ENUM,
        .valPtr=&cfg->mode, .enumNames=s_burnModes, .enumCount=VFX_SURFACE_BURN_MODE_COUNT,
        .maxInt=VFX_SURFACE_BURN_MODE_COUNT-1, .stepFloat=1.0f};
    const struct { const char *name; float *value; float lo, hi, step; } controls[] = {
        {"Radius", &cfg->radius, 0.25f, 12.0f, 0.25f},
        {"Path half-width", &cfg->pathWidth, 0.15f, 5.0f, 0.1f},
        {"Spread (s)", &cfg->spreadDuration, 0.05f, 6.0f, 0.05f},
        {"Hold (s)", &cfg->holdDuration, 0.0f, 10.0f, 0.25f},
        {"Fade (s)", &cfg->fadeDuration, 0.05f, 6.0f, 0.1f},
        {"Climb (m)", &cfg->climbHeight, 0.0f, 12.0f, 0.25f},
        {"Climb speed (m/s)", &cfg->climbSpeed, 0.1f, 8.0f, 0.1f},
        {"Heat", &cfg->intensity, 0.0f, 2.5f, 0.1f},
        {"Flame height (m)", &cfg->flameHeight, 0.0f, 2.0f, 0.05f}
    };
    int n = 1;
    for (size_t i = 0; i < sizeof(controls)/sizeof(controls[0]) && n < max; ++i)
        out[n++] = (VFX_ParamDef){.name=controls[i].name, .group="Surface Burn", .type=VFX_PARAM_FLOAT,
            .valPtr=controls[i].value, .minFloat=controls[i].lo, .maxFloat=controls[i].hi, .stepFloat=controls[i].step};
    return n;
}

static float Burn_Rand(unsigned int *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return (float)(*seed >> 8) / 16777216.0f;
}

static Vector3 Burn_Ground(const SurfaceBurn *burn, float u, float v)
{
    float x = burn->center.x + u * burn->axisU.x + v * burn->axisV.x;
    float z = burn->center.z + u * burn->axisU.z + v * burn->axisV.z;
    float h = MapManager_GetGroundHeightAt(x, z);
    if (!isfinite(h)) h = burn->cfg.source.y;
    return (Vector3){x,h,z};
}

static void Burn_BuildField(SurfaceBurn *b)
{
    const VFX_SurfaceBurnConfig *c = &b->cfg;
    float dx = c->target.x - c->source.x, dz = c->target.z - c->source.z;
    bool path = c->mode == VFX_SURFACE_BURN_MODE_PATH_AB;
    b->length = path ? hypotf(dx, dz) : 0.0f;
    b->axisU = b->length > 0.001f ? (Vector3){dx/b->length,0,dz/b->length} : (Vector3){1,0,0};
    b->axisV = (Vector3){-b->axisU.z, 0, b->axisU.x};
    b->width = path ? c->pathWidth : c->radius;
    b->halfV = b->width * 1.24f;
    b->halfU = b->halfV + b->length * 0.5f;
    b->center = c->source;
    b->center.x += b->axisU.x * (0.5f * b->length);
    b->center.z += b->axisU.z * (0.5f * b->length);
    b->minY = 1e30f;
    b->maxY = -1e30f;
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            float h = Burn_Ground(b, (i * (2.0f/3.0f) - 1.0f) * b->halfU,
                                    (j * (2.0f/3.0f) - 1.0f) * b->halfV).y;
            b->heights[j][i] = h;
            b->minY = fminf(b->minY, h);
            b->maxY = fmaxf(b->maxY, h);
        }
    }

    // Stratify the fire bases across the disc or lane. Only their phase,
    // height and flecks change during playback.
    unsigned int seed = c->seed ? (unsigned int)c->seed : (unsigned int)b->id * 2654435761u;
    b->sequence = seed & 4095u;
    b->phase = Burn_Rand(&seed) * 13.0f;
    float area = b->width * (3.141593f * b->width + 2.0f * b->length);
    b->count = c->flameHeight > 0.0f ? (int)fminf(VC_BURN_SITES, 9.0f + 2.8f * area) : 0;
    for (int i = 0; i < b->count; ++i) {
        BurnSite *site = &b->sites[i];
        float t = (i + Burn_Rand(&seed)) / b->count;
        float u, v, arrival;
        if (b->length > 0.001f) {
            float lateral = (Burn_Rand(&seed) - 0.5f) * 1.60f;
            u = (t - 0.5f) * b->length;
            v = lateral * b->width;
            arrival = 0.84f * t + 0.16f * lateral * lateral;
        } else {
            float a = b->phase + i * 2.399963f + Burn_Rand(&seed) * 0.70f;
            float r = sqrtf(t) * 0.90f;
            u = cosf(a) * r * b->width;
            v = sinf(a) * r * b->width;
            arrival = r;
        }
        site->base = Burn_Ground(b, u, v);
        site->arrival = c->spreadDuration * arrival;
        site->phase = Burn_Rand(&seed);
        site->scale = 0.60f + Burn_Rand(&seed) * 0.79f;
        site->credit = site->phase;
    }
}

// Accumulate fractional births, including only the part of this tick after
// ignition. Independent pulses keep clusters from flaring in unison.
static int Burn_SiteBirths(BurnSite *site, float time, float dt, float rate)
{
    float age = time - site->arrival;
    if (age <= 0.0f) return 0;
    float pulse = sinf(site->phase * 43.0f + time * (4.0f + 3.0f * site->phase));
    float front = 1.0f - Clamp(age * 1.65f, 0.0f, 1.0f);
    site->credit += fminf(dt, age) * rate * (0.84f + 0.57f * pulse + front);
    int count = (int)site->credit;
    site->credit -= count;
    return count;
}

int VC_SurfaceBurn_GetActiveCount(void)
{
    int n = 0;
    for (int i = 0; i < VC_BURN_CAPACITY; ++i) n += s_burns[i].id != 0;
    return n;
}

static void Burn_RequestScene(void)
{
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestFullResolutionDepth();
}

int VFX_ComposeSurfaceBurn(const VFX_SurfaceBurnConfig *cfg)
{
    VFX_SurfaceBurnConfig c = cfg ? *cfg : VFX_SurfaceBurn_DefaultConfig();
    if (c.mode != VFX_SURFACE_BURN_MODE_RADIAL && c.mode != VFX_SURFACE_BURN_MODE_PATH_AB) return -1;
    if (!isfinite(c.source.x) || !isfinite(c.source.z) || !isfinite(c.source.y) ||
        (c.mode == VFX_SURFACE_BURN_MODE_PATH_AB && (!isfinite(c.target.x) || !isfinite(c.target.z)))) return -1;
    c.radius = Clamp(c.radius, 0.25f, 12.0f);
    c.pathWidth = Clamp(c.pathWidth, 0.15f, 5.0f);
    c.climbHeight = Clamp(c.climbHeight, 0.0f, 12.0f);
    c.climbSpeed = Clamp(c.climbSpeed, 0.1f, 8.0f);
    c.spreadDuration = fmaxf(c.spreadDuration, 0.05f);
    c.holdDuration = fmaxf(c.holdDuration, 0.0f);
    c.fadeDuration = fmaxf(c.fadeDuration, 0.05f);
    c.flameHeight = Clamp(c.flameHeight, 0.0f, 2.0f);
    c.intensity = Clamp(c.intensity, 0.0f, 2.5f);
    SurfaceBurn *slot = &s_burns[0];
    for (int i = 0; i < VC_BURN_CAPACITY; ++i) {
        if (!s_burns[i].id) { slot = &s_burns[i]; break; }
        if (s_burns[i].time > slot->time) slot = &s_burns[i];
    }
    Burn_Release(slot);
    slot->id = s_burnNext;
    s_burnNext = s_burnNext == INT_MAX ? 1 : s_burnNext + 1;
    slot->time = 0;
    slot->cfg = c;
    Burn_BuildField(slot);
    Burn_RequestScene();
    return slot->id;
}

int VFX_ComposeSurfaceBurnRadial(Vector3 center, float radius, const VFX_SurfaceBurnConfig *cfg)
{
    VFX_SurfaceBurnConfig c = cfg ? *cfg : VFX_SurfaceBurn_DefaultConfig();
    c.mode = VFX_SURFACE_BURN_MODE_RADIAL;
    c.source = center;
    c.radius = radius;
    return VFX_ComposeSurfaceBurn(&c);
}

int VFX_ComposeSurfaceBurnPath(Vector3 a, Vector3 b, float halfWidth, const VFX_SurfaceBurnConfig *cfg)
{
    VFX_SurfaceBurnConfig c = cfg ? *cfg : VFX_SurfaceBurn_DefaultConfig();
    c.mode = VFX_SURFACE_BURN_MODE_PATH_AB;
    c.source = a;
    c.target = b;
    c.pathWidth = halfWidth;
    return VFX_ComposeSurfaceBurn(&c);
}

void VFX_KillSurfaceBurn(int handle)
{
    for (int i = 0; i < VC_BURN_CAPACITY; ++i)
        if (s_burns[i].id == handle) Burn_Release(&s_burns[i]);
}

void VFX_SurfaceBurn_KillAll(void)
{
    for (int i = 0; i < VC_BURN_CAPACITY; ++i) Burn_Release(&s_burns[i]);
}

void VC_SurfaceBurn_Update(float dt)
{
    bool alive = false;
    for (int i = 0; i < VC_BURN_CAPACITY; ++i) {
        SurfaceBurn *b = &s_burns[i];
        if (!b->id) continue;
        b->time += fmaxf(0.0f, dt);
        if (b->time >= b->cfg.spreadDuration + b->cfg.holdDuration + b->cfg.fadeDuration) {
            Burn_Release(b);
            continue;
        }
        alive = true;
        if (dt > 0.0f && b->count && b->cfg.intensity > 0.0f)
            Burn_EmitGuided(b, fminf(dt, 0.066f));
    }
    if (alive) Burn_RequestScene();
}
