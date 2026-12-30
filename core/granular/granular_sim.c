#include "core/granular/granular_sim.h"
#include "core/granular/granular_gpu.h"
#include "core/granular/granular_dem_cpu.inl"
#include "core/motion/motion_fields.h"
#include "core/vfx_render.h"
#include "core/gfx_quality.h"
#if !defined(CORE_GRANULAR_HEADLESS_TEST)
#include "core/map_manager.h"
#endif
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <string.h>

static GranularGrainState s_cpuGrains[GRANULAR_CPU_MAX_GRAINS];
static int s_cpuGrainCount = 0;
static unsigned int s_generation;
static bool s_granularInit = false;
static bool s_usingGpu = false;
static GranularMaterialId s_activeMatId = GRANULAR_MAT_DESERT_SAND;
static Vector3 s_receiverPoint = {0.0f, 0.0f, 0.0f};
static Vector3 s_receiverNormal = {0.0f, 1.0f, 0.0f};
static float s_totalShearWork = 0.0f;
static float s_simElapsedTime = 0.0f;
static float s_lastSimDt=1.0f/60.0f;

static GranularWaveDesc s_waves[GRANULAR_MAX_ACTIVE_WAVES];
static int s_waveCount = 0;

static Vector3 s_cpuImpCenter = {0};
static float s_cpuImpRadius = 0.0f;
static Vector3 s_cpuImpAccel = {0};
static float s_cpuImpSwirl = 0.0f;

static bool s_cpuFunnelActive = false;
static Vector3 s_cpuFunnelBase = {0};
static Vector3 s_cpuFunnelPrevBase = {0};
static bool s_cpuFunnelHasPrev = false;
static Vector3 s_cpuFunnelVel = {0};
static float s_cpuFunnelSpinDown = 0.0f;
static float s_cpuFunnelSpinDownT = 0.0f;
#define GRANULAR_FUNNEL_SPINDOWN_SEC 0.55f
static float s_cpuFunnelBaseR = 0.42f;
static float s_cpuFunnelTopR = 1.65f;
static float s_cpuFunnelH = 3.6f;
static float s_cpuFunnelSwirl = 13.5f;
static float s_cpuFunnelUpdraft = 3.4f;
static float s_cpuFunnelSwayAmp = 0.24f;
static float s_cpuFunnelImplosion = 0.0f;

#define GRANULAR_BED_GRID_DIM 32
static GranularGrainState s_mapBed[GRANULAR_MAP_BED_MAX];
static int s_bedNext[GRANULAR_MAP_BED_MAX];
static int s_bedCellHead[GRANULAR_BED_GRID_DIM * GRANULAR_BED_GRID_DIM];
static int s_mapBedCount = 0;
static GranularBedWakeFn s_bedWake = NULL;
static void *s_bedWakeCtx = NULL;
static float s_bedMinX = -20.0f, s_bedMinZ = -20.0f, s_bedCellSpan = 1.25f;

static float GranularSim_Hash01(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x & 0x00ffffffu) / 16777216.0f;
}

bool GranularSim_Init(void)
{
    if (s_granularInit) return true;
    s_granularInit = true;
    s_usingGpu = GranularGpu_Init();
    return true;
}

void GranularSim_Unload(void)
{
    GranularSim_Reset();
    GranularSim_ClearMapBed();
    GranularGpu_Unload();
    s_cpuGrainCount = 0;
    s_usingGpu = false;
    s_granularInit = false;
    s_totalShearWork = 0.0f;
}

void GranularSim_Reset(void)
{
    s_generation++;
    s_cpuGrainCount = 0;
    s_totalShearWork = 0.0f;
    s_simElapsedTime = 0.0f;
    s_lastSimDt=1.0f/60.0f;
    s_cpuImpRadius=0;
    s_cpuFunnelActive=false; s_cpuFunnelHasPrev=false;
    s_cpuFunnelSpinDown=s_cpuFunnelSpinDownT=s_cpuFunnelImplosion=0;
    s_cpuFunnelVel=(Vector3){0};
    s_waveCount = 0;
    memset(s_waves, 0, sizeof(s_waves));
    GranularGpu_Clear();
}

unsigned int GranularSim_GetGeneration(void)
{
    return s_generation;
}

static int GranularSim_Capacity(bool gpu)
{
    if (!gpu) return GRANULAR_CPU_MAX_GRAINS;
    int quality = GfxQuality_Get();
    return quality <= GFX_LOW ? 1024 : quality >= GFX_HIGH ? GRANULAR_GPU_MAX_GRAINS : 2048;
}

int GranularSim_GetAvailableCount(void)
{
    bool gpu = s_usingGpu && GranularGpu_IsAvailable();
    int available = GranularSim_Capacity(gpu) - (gpu ? GranularGpu_GetGrainCount() : s_cpuGrainCount);
    return available > 0 ? available : 0;
}

/* Keep live wave indices stable. An empty tail need not be uploaded or scanned. */
static void GranularSim_TrimWaves(void)
{
    while (s_waveCount && s_waves[s_waveCount - 1].kind == GRANULAR_WAVE_NONE) s_waveCount--;
}

void GranularSim_RemoveOwner(int owner)
{
    if (owner <= 0) return;
    for (int i = 0; i < s_waveCount; i++) {
        if (s_waves[i].owner == owner) s_waves[i].kind = GRANULAR_WAVE_NONE;
    }
    GranularSim_TrimWaves();
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_RemoveOwner(owner);
    } else {
        int alive = 0;
        for (int i = 0; i < s_cpuGrainCount; i++) {
            if (s_cpuGrains[i].owner == owner) continue;
            if (i != alive) s_cpuGrains[alive] = s_cpuGrains[i];
            alive++;
        }
        s_cpuGrainCount = alive;
    }
}

static int GranularSim_SubmitCluster(const GranularGrainState *grains, int count,
                                     Vector3 receiverPoint, Vector3 receiverNormal, bool replace)
{
    if (!grains || count <= 0 || !Granular_IsFiniteVec(receiverPoint)) return 0;
    if (!s_granularInit) GranularSim_Init();

    bool gpu = s_usingGpu && GranularGpu_IsAvailable();
    int active = replace ? 0 : (gpu ? GranularGpu_GetGrainCount() : s_cpuGrainCount);
    int available = GranularSim_Capacity(gpu) - active;
    if (available <= 0) return 0;
    if (count > available) count = available;
    float maxR = 0.03f;
    for (int i = 0; i < count; i++) {
        if (!Granular_IsValidGrain(&grains[i]) || grains[i].owner != grains[0].owner) return 0;
        if (grains[i].radius > maxR) maxR = grains[i].radius;
    }

    if (replace) {
        s_generation++;
        for (int i = 0; i < s_waveCount; i++) {
            if (s_waves[i].owner > 0) s_waves[i].kind = GRANULAR_WAVE_NONE;
        }
        GranularSim_TrimWaves();
    }
    if (!active) {
        s_activeMatId = grains[0].materialId < GRANULAR_MAT_COUNT
            ? (GranularMaterialId)grains[0].materialId : GRANULAR_MAT_DESERT_SAND;
        s_receiverPoint = receiverPoint;
        float lenSq = Vector3LengthSqr(receiverNormal);
        s_receiverNormal = isfinite(lenSq) && lenSq > 1e-5f
            ? Vector3Normalize(receiverNormal) : (Vector3){0.0f, 1.0f, 0.0f};
    }
    if (gpu) {
        if (active) return GranularGpu_AppendGrains(grains, count, receiverPoint, receiverNormal, maxR * 2.3f);
        GranularGpu_UploadGrains(grains, count, s_receiverPoint, s_receiverNormal, maxR * 2.3f,
                                 GranularSim_GetMaterialProfile(s_activeMatId));
        s_cpuGrainCount = 0;
    } else {
        memcpy(&s_cpuGrains[active], grains, (size_t)count * sizeof(GranularGrainState));
        s_cpuGrainCount = active + count;
    }
    return count;
}

int GranularSim_SpawnCluster(const GranularGrainState *grains, int count,
                             Vector3 receiverPoint, Vector3 receiverNormal)
{
    return GranularSim_SubmitCluster(grains, count, receiverPoint, receiverNormal, true);
}

int GranularSim_AppendCluster(const GranularGrainState *grains, int count,
                              Vector3 receiverPoint, Vector3 receiverNormal)
{
    return GranularSim_SubmitCluster(grains, count, receiverPoint, receiverNormal, false);
}

int GranularSim_ScatterBed(Vector3 center, float radius, int count,
                           const GranularMaterialId *palette, int paletteCount,
                           float grainRadius, float lifetime, unsigned int seed)
{
    if (count <= 0 || !Granular_IsFiniteVec(center) || !isfinite(radius) || radius <= 0.0f || !isfinite(grainRadius) || !isfinite(lifetime)) return 0;
    if (!palette || paletteCount <= 0) {
        static const GranularMaterialId k_defaultPal[1] = {GRANULAR_MAT_DRY_LEAF};
        palette = k_defaultPal;
        paletteCount = 1;
    }
    if (!s_granularInit) GranularSim_Init();
    int available = GranularSim_GetAvailableCount();
    if (!available) return 0;
    if (count > available) count = available;

    static GranularGrainState s_bedBuf[GRANULAR_GPU_MAX_GRAINS];
    float rBase = grainRadius > 0.004f ? grainRadius : 0.032f;
    float lifeBase = lifetime > 0.2f ? lifetime : 8.0f;

    for (int i = 0; i < count; i++) {
        unsigned int h = (unsigned int)i * 747796405u + seed * 2891336453u + 17u;
        float u0 = GranularSim_Hash01(h + 1u);
        float u1 = GranularSim_Hash01(h + 2u);
        float u2 = GranularSim_Hash01(h + 3u);
        float u3 = GranularSim_Hash01(h + 4u);

        float ang = u0 * 6.2831853f;
        float rad = sqrtf(u1) * radius;
        GranularMaterialId matId = palette[i % paletteCount];
        if (matId < 0 || matId >= GRANULAR_MAT_COUNT) matId = GRANULAR_MAT_DRY_LEAF;
        float r = rBase * (0.75f + 0.50f * u2);

        s_bedBuf[i] = (GranularGrainState){
            .position   = {center.x + cosf(ang) * rad, center.y + r, center.z + sinf(ang) * rad},
            .velocity   = {0.0f, 0.0f, 0.0f},
            .radius     = r,
            .lifetime   = lifeBase * (0.88f + 0.24f * u3),
            .seed       = u0,
            .contactAO  = 0.25f,
            .materialId = (uint32_t)matId,
            .flags      = 1u // Pre-settled resting bed ready for Shields entrainment
        };
    }

    return GranularSim_AppendCluster(s_bedBuf, count, center, (Vector3){0.0f, 1.0f, 0.0f});
}

int GranularSim_SpawnWave(const GranularWaveDesc *wave)
{
    if (!Granular_IsValidWave(wave)) return -1;
    for (int i = 0; i < s_waveCount; i++) {
        if (s_waves[i].kind == GRANULAR_WAVE_NONE || s_waves[i].elapsed >= s_waves[i].duration) {
            s_waves[i] = *wave;
            s_waves[i].elapsed = 0.0f;
            return i;
        }
    }
    if (s_waveCount < GRANULAR_MAX_ACTIVE_WAVES) {
        int idx = s_waveCount++;
        s_waves[idx] = *wave;
        s_waves[idx].elapsed = 0.0f;
        return idx;
    }
    // Composer waves may fail without disrupting another effect's field.
    if (wave->owner > 0) return -1;
    // Independent legacy sources still recycle the oldest slot.
    int oldest = 0;
    for (int i = 1; i < GRANULAR_MAX_ACTIVE_WAVES; i++) {
        if (s_waves[i].elapsed > s_waves[oldest].elapsed) oldest = i;
    }
    s_waves[oldest] = *wave;
    s_waves[oldest].elapsed = 0.0f;
    return oldest;
}

void GranularSim_ClearWaves(void)
{
    s_waveCount = 0;
    memset(s_waves, 0, sizeof(s_waves));
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_SetWaves(NULL, 0);
    }
}

void GranularSim_ApplyForceImpulse(Vector3 center, float radius,
                                   Vector3 forceAccel, float swirlRadPerSec)
{
    if (!Granular_IsFiniteVec(center) || !Granular_IsFiniteVec(forceAccel) || !isfinite(radius) || !isfinite(swirlRadPerSec)) return;
    if (s_mapBedCount > 0 && radius > 0.01f) {
        Vector3 wakeImp = {forceAccel.x * 0.12f, fmaxf(forceAccel.y * 0.12f, 1.4f), forceAccel.z * 0.12f};
        GranularSim_WakeMapBedNear(center, radius, wakeImp);
    }
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_SetImpulse(center, radius, forceAccel, swirlRadPerSec);
    } else {
        s_cpuImpCenter = center;
        s_cpuImpRadius = radius;
        s_cpuImpAccel = forceAccel;
        s_cpuImpSwirl = swirlRadPerSec;
    }
}

void GranularSim_SetTornadoFunnelEx(Vector3 basePos, float baseRadius, float topRadius,
                                    float height, float swirlSpeed, float updraftSpeed,
                                    float swayAmp, float implosionPull, bool active)
{
    if (active && (!Granular_IsFiniteVec(basePos) || !isfinite(baseRadius) || baseRadius<=0 ||
        !isfinite(topRadius) || topRadius<=0 || !isfinite(height) || height<=0 ||
        !isfinite(swirlSpeed) || !isfinite(updraftSpeed) || !isfinite(swayAmp) || !isfinite(implosionPull))) return;
    if (active) {
        s_cpuFunnelActive = true;
        s_cpuFunnelBase = basePos;
        s_cpuFunnelTopR = topRadius;
        s_cpuFunnelUpdraft = updraftSpeed;
        s_cpuFunnelSwayAmp = swayAmp > 0.001f ? swayAmp : 0.24f;
        s_cpuFunnelImplosion = Clamp(implosionPull, 0.0f, 1.0f);
    } else if (!s_usingGpu || !GranularGpu_IsAvailable()) {
        /* CPU spin-down handled below */
    } else {
        s_cpuFunnelActive = false;
    }

    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_SetTornadoFunnelEx(basePos, baseRadius, topRadius, height,
                                       swirlSpeed, updraftSpeed,
                                       s_cpuFunnelSwayAmp, s_cpuFunnelImplosion, active);
    } else if (active) {
        s_cpuFunnelActive = true;
        s_cpuFunnelSpinDown = 0.0f;
        s_cpuFunnelSpinDownT = 0.0f;
        if (s_cpuFunnelHasPrev) {
            float dtEst = fmaxf(s_lastSimDt,0.001f); /* last simulated frame */
            Vector3 v = Vector3Scale(Vector3Subtract(basePos, s_cpuFunnelPrevBase), 1.0f / dtEst);
            float spd = Vector3Length(v);
            if (!isfinite(spd)) v=(Vector3){0};
            else if (spd > 25.0f) v = Vector3Scale(v, 25.0f / spd);
            s_cpuFunnelVel = Vector3Lerp(s_cpuFunnelVel, v, 1.0f-expf(-35.8702f*dtEst));
        } else {
            s_cpuFunnelVel = (Vector3){0};
            s_cpuFunnelHasPrev = true;
        }
        s_cpuFunnelPrevBase = basePos;
        s_cpuFunnelBase = basePos;
        s_cpuFunnelBaseR = baseRadius;
        s_cpuFunnelTopR = topRadius;
        s_cpuFunnelH = height;
        s_cpuFunnelSwirl = swirlSpeed;
        s_cpuFunnelUpdraft = updraftSpeed;
        s_receiverPoint = basePos;
    } else {
        /* Spin-down collapse instead of cutting centripetal force (starburst). */
        if (s_cpuFunnelActive && s_cpuFunnelSpinDownT <= 0.0f) {
            s_cpuFunnelSpinDownT = GRANULAR_FUNNEL_SPINDOWN_SEC;
            s_cpuFunnelSpinDown = 0.0f;
            s_cpuFunnelImplosion = 0.0f;
            s_cpuFunnelVel = Vector3Scale(s_cpuFunnelVel, 0.35f);
        }
        s_cpuFunnelHasPrev = false;
    }
}

void GranularSim_SetTornadoFunnel(Vector3 basePos, float baseRadius, float topRadius,
                                  float height, float swirlSpeed, float updraftSpeed,
                                  bool active)
{
    GranularSim_SetTornadoFunnelEx(basePos, baseRadius, topRadius, height,
                                   swirlSpeed, updraftSpeed, 0.24f, 0.0f, active);
}

void GranularSim_ReleaseHaboobBurst(Vector3 epicenter, float radius,
                                    float radialSpeed, float tangentialSpeed,
                                    float updraftSpeed)
{
    /* Release funnel confinement cleanly so outward Haboob blast flings rocks & sand ballistically */
    s_cpuFunnelActive = false;
    s_cpuFunnelSpinDownT = 0.0f;
    s_cpuFunnelSpinDown = 0.0f;
    s_cpuFunnelImplosion = 0.0f;
    s_cpuFunnelHasPrev = false;
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_SetTornadoFunnelEx(epicenter, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false);
    }

    float r = radius > 0.5f ? radius : 4.5f;
    /* Negative inwardPull in GRANULAR_WAVE_RADIAL_IMPULSE drives strong outward radial sling */
    GranularWaveDesc blast = {
        .kind       = GRANULAR_WAVE_RADIAL_IMPULSE,
        .origin     = Vector3Add(epicenter, (Vector3){0.0f, 0.35f, 0.0f}),
        .direction  = {0.0f, 1.0f, 0.0f},
        .radius     = r,
        .axialSpeed = updraftSpeed > 0.0f ? updraftSpeed : 6.5f,
        .swirlSpeed = tangentialSpeed,
        .inwardPull = -fabsf(radialSpeed > 0.0f ? radialSpeed : 18.0f) * 3.8f,
        .liftAccel  = updraftSpeed > 0.0f ? updraftSpeed * 2.2f : 12.0f,
        .duration   = 0.24f,
        .attackTime = 0.02f,
        .fadeTime   = 0.14f
    };
    GranularSim_SpawnWave(&blast);
    GranularSim_ApplyForceImpulse(epicenter, r, (Vector3){0.0f, updraftSpeed * 1.4f, 0.0f}, tangentialSpeed * 0.5f);
}

void GranularSim_Update(float dt)
{
    dt=Granular_StepTime(dt);
    if (!s_granularInit || dt <= 0.0f) return;
    s_lastSimDt=dt;
    float startTime=s_simElapsedTime;
    s_simElapsedTime += dt;
    /* Expired waves must never wake sleeping debris. */
    for (int i=0;i<s_waveCount;i++) {
        if (!Granular_IsValidWave(&s_waves[i]) || s_waves[i].elapsed>=s_waves[i].duration)
            s_waves[i].kind=GRANULAR_WAVE_NONE;
    }

    GranularSim_TrimWaves();
    if (s_mapBedCount > 0) {
        if (s_cpuFunnelActive) {
            GranularSim_WakeMapBedNear(s_cpuFunnelBase, fmaxf(s_cpuFunnelTopR * 1.1f, 1.8f),
                                       (Vector3){0.0f, fmaxf(s_cpuFunnelUpdraft * 0.65f, 1.8f), 0.0f});
        }
        for (int i = 0; i < s_waveCount; i++) {
            if (s_waves[i].kind != GRANULAR_WAVE_NONE) {
                const GranularWaveDesc *w=&s_waves[i];
                float wR = fmaxf(w->radius, w->topRadius);
                Vector3 wakeCenter=w->origin;
                if (w->kind==GRANULAR_WAVE_TRAVELLING_JET) {
                    Vector3 dir=Vector3Normalize(w->direction);
                    if (Vector3LengthSqr(dir)<1e-5f) dir=(Vector3){1,0,0};
                    float length=w->length>0.5f?w->length:12.0f;
                    float front=Clamp(w->waveSpeed*(w->elapsed+dt),0.0f,length);
                    wakeCenter=Vector3Add(w->origin,Vector3Scale(dir,front));
                    wR=fmaxf(0.2f,w->radius+(w->topRadius-w->radius)*(front/length));
                    wR+=fabsf(w->waveSpeed)*dt; /* conservative swept XZ wake approximation */
                }
                if (wR > 0.1f) {
                    GranularSim_WakeMapBedNear(wakeCenter, wR,
                                               (Vector3){0.0f, fmaxf(s_waves[i].liftAccel * 0.15f, 1.4f), 0.0f});
                }
            }
        }
    }

    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_SetWaves(s_waves, s_waveCount);
        GranularGpu_Update(dt);
        for (int i = 0; i < s_waveCount; i++) {
            if (s_waves[i].kind != GRANULAR_WAVE_NONE) s_waves[i].elapsed += dt;
        }
        return;
    }

    if (s_cpuGrainCount <= 0) {
        for(int i=0;i<s_waveCount;i++) if(s_waves[i].kind!=GRANULAR_WAVE_NONE) s_waves[i].elapsed+=dt;
        s_cpuImpRadius=0.0f;
        if (s_cpuFunnelSpinDownT>0.0f) {
            s_cpuFunnelSpinDownT=fmaxf(0.0f,s_cpuFunnelSpinDownT-dt);
            if(s_cpuFunnelSpinDownT==0.0f) {s_cpuFunnelActive=false;s_cpuFunnelSpinDown=0;s_cpuFunnelVel=(Vector3){0};}
        }
        return;
    }

    if (s_cpuImpRadius > 0.001f) {
        for (int i = 0; i < s_cpuGrainCount; i++) {
            if (s_cpuGrains[i].lifetime <= 0.0f) continue;
            Vector3 rel = Vector3Subtract(s_cpuGrains[i].position, s_cpuImpCenter);
            float d = Vector3Length(rel);
            if (d < s_cpuImpRadius) {
                float w = 1.0f - d / s_cpuImpRadius;
                w *= w;
                s_cpuGrains[i].velocity = Vector3Add(s_cpuGrains[i].velocity,
                    Vector3Scale(s_cpuImpAccel, w * dt));
                if (fabsf(s_cpuImpSwirl) > 0.001f) {
                    Vector3 tang = {-rel.z, 0.0f, rel.x};
                    float tl = Vector3Length(tang);
                    if (tl > 1e-4f) {
                        s_cpuGrains[i].velocity = Vector3Add(s_cpuGrains[i].velocity,
                            Vector3Scale(tang, (s_cpuImpSwirl * w * 4.0f * dt) / tl));
                    }
                }
            }
        }
        s_cpuImpRadius = 0.0f;
    }

    if (s_cpuFunnelSpinDownT > 0.0f) {
        s_cpuFunnelSpinDownT -= dt;
        s_cpuFunnelSpinDown = Clamp(1.0f - s_cpuFunnelSpinDownT / GRANULAR_FUNNEL_SPINDOWN_SEC, 0.0f, 1.0f);
        s_cpuFunnelVel = Vector3Scale(s_cpuFunnelVel, expf(-5.0f * dt));
        if (s_cpuFunnelSpinDownT <= 0.0f) {
            s_cpuFunnelActive = false;
            s_cpuFunnelSpinDown = 0.0f;
            s_cpuFunnelVel = (Vector3){0};
        }
    }

    if (s_cpuFunnelActive) {
        const float captureSq = GranularCpu_FunnelCaptureSq(s_cpuFunnelBaseR, s_cpuFunnelTopR);
        const float s_cpuFunnelTime=s_simElapsedTime;
        const float sd = s_cpuFunnelSpinDown;
        const float conf = sd > 0.0f ? (1.0f - 0.25f * sd) : 1.0f;
        for (int i = 0; i < s_cpuGrainCount; i++) {
            if (s_cpuGrains[i].lifetime <= 0.0f) continue;
            Vector3 pos = s_cpuGrains[i].position;
            Vector3 vel = s_cpuGrains[i].velocity;
            float seed = s_cpuGrains[i].seed;
            float offsetX = pos.x - s_cpuFunnelBase.x;
            float offsetZ = pos.z - s_cpuFunnelBase.z;
            if (offsetX * offsetX + offsetZ * offsetZ > captureSq) continue;
            float h = pos.y - s_cpuFunnelBase.y;
            if (h > s_cpuFunnelH && sd < 0.25f) {
                float f1 = fmodf(seed * 13.7f + s_cpuFunnelTime * 3.1f, 1.0f);
                float aWrap = f1 * 6.28318f;
                float rWrap = s_cpuFunnelBaseR * (0.35f + 0.65f * fmodf(seed * 29.3f, 1.0f));
                pos.x = s_cpuFunnelBase.x + cosf(aWrap) * rWrap;
                pos.z = s_cpuFunnelBase.z + sinf(aWrap) * rWrap;
                pos.y = s_cpuFunnelBase.y + 0.04f + 0.28f * fmodf(seed * 7.1f, 1.0f);
                vel = (Vector3){s_cpuFunnelVel.x - sinf(aWrap) * s_cpuFunnelSwirl,
                                s_cpuFunnelUpdraft * 0.85f,
                                s_cpuFunnelVel.z + cosf(aWrap) * s_cpuFunnelSwirl};
                s_cpuGrains[i].position = pos;
                s_cpuGrains[i].velocity = vel;
                h = pos.y - s_cpuFunnelBase.y;
            }

            float hn = Clamp(h / fmaxf(s_cpuFunnelH, 0.25f), 0.0f, 1.0f);
            float impl = Clamp(s_cpuFunnelImplosion, 0.0f, 1.0f);
            float hc = hn > 0.0001f ? hn : 0.0001f;
            float baseSkirt = expf(-hn * 10.5f) * s_cpuFunnelBaseR * 0.95f;
            float waistR = s_cpuFunnelBaseR * 0.78f + (s_cpuFunnelTopR * 0.88f - s_cpuFunnelBaseR * 0.78f) * powf(hc, 1.22f);
            float crownT = Clamp((hn - 0.66f) / 0.34f, 0.0f, 1.0f);
            float crownS = crownT * crownT * (3.0f - 2.0f * crownT);
            float anvilCrown = powf(crownS, 1.85f) * s_cpuFunnelTopR * 0.22f;
            float coneR = (waistR + baseSkirt + anvilCrown) * (1.0f - 0.52f * impl);
            float rBias = 0.64f + 0.38f * fmodf(seed * 11.37f, 1.0f);
            float targetR = coneR * rBias * (1.0f - 0.35f * sd);

            float swayAmp = s_cpuFunnelSwayAmp * (1.0f - 0.45f * impl);
            float h13 = powf(hc, 1.3f);
            float h17 = powf(hc, 1.7f);
            float tiltX = Clamp(s_cpuFunnelVel.x * 0.085f, -0.65f, 0.65f);
            float tiltZ = Clamp(s_cpuFunnelVel.z * 0.085f, -0.65f, 0.65f);
            float sx = ((sinf(s_cpuFunnelTime * 2.2f + hn * 3.4f) * 0.72f +
                         sinf(s_cpuFunnelTime * 3.8f - hn * 5.2f) * 0.28f) * swayAmp * h13 + tiltX * h17) * (1.0f - sd);
            float sz = ((cosf(s_cpuFunnelTime * 1.8f + hn * 2.9f + 0.7f) * 0.72f +
                         cosf(s_cpuFunnelTime * 3.2f + hn * 4.5f) * 0.28f) * swayAmp * h13 + tiltZ * h17) * (1.0f - sd);
            float rx = pos.x - (s_cpuFunnelBase.x + sx);
            float rz = pos.z - (s_cpuFunnelBase.z + sz);
            float r = sqrtf(rx * rx + rz * rz);
            float invR = r > 1e-4f ? 1.0f / r : 1.0f;
            float radX = r > 1e-4f ? rx * invR : cosf(seed * 6.28318f);
            float radZ = r > 1e-4f ? rz * invR : sinf(seed * 6.28318f);
            float tangX = -radZ;
            float tangZ =  radX;

            /* Ground-floor tremor & inward spiral scouring for resting debris before entrainment */
            if (s_cpuGrains[i].flags == 1u) {
                float suctionR = fmaxf(s_cpuFunnelTopR * 2.2f, 2.8f) + impl * 1.8f;
                if (r < suctionR && sd < 0.25f) {
                    float inf = 1.0f - r / suctionR;
                    float pull = (4.8f + impl * 7.5f) * inf;
                    s_cpuGrains[i].velocity.x += (-radX * pull + tangX * pull * 0.65f) * dt;
                    s_cpuGrains[i].velocity.z += (-radZ * pull + tangZ * pull * 0.65f) * dt;
                    s_cpuGrains[i].velocity.y += (1.2f + inf * 3.2f + impl * 3.5f) * dt;
                    if (r < fmaxf(s_cpuFunnelBaseR * 3.2f, 1.25f) + impl * 1.2f) {
                        s_cpuGrains[i].flags = 0u;
                        s_cpuGrains[i].velocity.y = fmaxf(s_cpuGrains[i].velocity.y, 2.4f + 2.2f * fmodf(seed * 9.7f, 1.0f));
                    }
                }
                continue;
            }

            /* Storm-relative velocity: the funnel frame translates with its base. */
            float vrx = vel.x - s_cpuFunnelVel.x;
            float vrz = vel.z - s_cpuFunnelVel.z;
            float vTang = vrx * tangX + vrz * tangZ;
            float rRatio = Clamp(r / fmaxf(coneR, 0.15f), 0.25f, 1.0f);
            float spinBoost = 1.0f + 0.65f * impl;
            float targetTang = s_cpuFunnelSwirl * spinBoost * rRatio * (1.0f - sd);
            float tangAcc = (targetTang - vTang) * 10.5f * conf;

            float vRad = vrx * radX + vrz * radZ;
            float centripetalAcc = -(vTang * vTang) / fmaxf(r, 0.08f);
            float radAcc = (centripetalAcc + (targetR - r) * (55.0f + 22.0f * impl) - vRad * 11.0f) * conf;

            const GranularMaterialProfile *gm = GranularSim_GetMaterialProfile((GranularMaterialId)s_cpuGrains[i].materialId);
            float massKg = gm->referenceMassKg > 0.0002f ? gm->referenceMassKg : 0.012f;
            float buoyancyStrat = Clamp(0.012f / massKg, 0.42f, 1.55f) + gm->liftCoefficient * 0.18f;
            float targetVy = s_cpuFunnelUpdraft * buoyancyStrat * (0.75f + 0.50f * fmodf(seed * 5.3f, 1.0f)) * (1.0f - sd) - 2.2f * sd;
            if (impl > 0.05f) {
                float coreY = s_cpuFunnelBase.y + s_cpuFunnelH * 0.34f + sinf(seed * 31.4f) * (s_cpuFunnelH * 0.16f);
                float compressVy = (coreY - pos.y) * 4.2f;
                targetVy = targetVy * (1.0f - impl) + compressVy * impl;
            }
            float yAcc = (9.81f * (1.0f - 0.65f * sd) + (targetVy - vel.y) * 7.0f) * conf;

            /* Frame tracking: only grains inside the capture radius follow the storm,
             * so stragglers are not dragged across the arena into a curtain. */
            float capture = fmaxf(coneR * 2.2f, 2.5f);
            float trackW = r < capture ? (1.0f - r / capture) : 0.0f;
            float trackK = 6.5f * conf * trackW;

            s_cpuGrains[i].velocity.x += (radX * radAcc + tangX * tangAcc + (s_cpuFunnelVel.x - vel.x) * trackK) * dt;
            s_cpuGrains[i].velocity.y += yAcc * dt;
            s_cpuGrains[i].velocity.z += (radZ * radAcc + tangZ * tangAcc + (s_cpuFunnelVel.z - vel.z) * trackK) * dt;
        }
    }

    if (MotionFields_GetGuideCount() > 0 || MotionFields_GetTargetCount() > 0) {
        for (int i = 0; i < s_cpuGrainCount; i++) {
            if (s_cpuGrains[i].lifetime <= 0.0f) continue;
            const GranularMaterialProfile *gm = GranularSim_GetMaterialProfile((GranularMaterialId)s_cpuGrains[i].materialId);
            float massKg = gm->referenceMassKg > 1e-5f ? gm->referenceMassKg : 0.012f;
            bool isBotanical = (gm->morphology == GRANULAR_MORPH_PLANAR_LAMINA ||
                                gm->morphology == GRANULAR_MORPH_ELONGATED_TWIG);
            unsigned int recvMask = MOTION_RECEIVER_PARTICLE | MOTION_RECEIVER_GRANULAR | (isBotanical ? MOTION_RECEIVER_FOLIAGE : 0u);
            MotionFieldSample sample = {0};
            MotionFields_Sample(s_cpuGrains[i].position, s_cpuGrains[i].velocity,
                                massKg, dt, recvMask, NULL, &sample);
            Vector3 mfAcc = Vector3Add(sample.accelerationMps2,
                                       Vector3Scale(sample.forceNewtons, 1.0f / massKg));
            if (s_cpuGrains[i].flags == 1u) {
                float airSpeed = Vector3Length(sample.airflowVelocity);
                float liftForce = mfAcc.y + airSpeed;
                if (liftForce < gm->criticalEntrainmentMps) continue;
                s_cpuGrains[i].flags = 0u;
            }
            s_cpuGrains[i].velocity = Vector3Add(s_cpuGrains[i].velocity,
                                                 Vector3Scale(mfAcc, dt));
            Vector3 airDelta = Vector3Subtract(sample.airflowVelocity, s_cpuGrains[i].velocity);
            float coupleHz = isBotanical ? 4.8f : 2.5f;
            s_cpuGrains[i].velocity = Vector3Add(s_cpuGrains[i].velocity,
                                                 Vector3Scale(airDelta, fminf(dt * coupleHz, 1.0f)));
        }
    }

    s_totalShearWork += GranularSim_StepCpuDeterministicWithWaves(
        s_cpuGrains, s_cpuGrainCount, NULL, s_waves, s_waveCount,
        dt, startTime, s_receiverPoint, s_receiverNormal);

    /* CPU has no external per-grain handles; stable compaction reclaims slots. */
    int alive = 0;
    for (int i = 0; i < s_cpuGrainCount; i++) {
        if (s_cpuGrains[i].lifetime > 0.0f) {
            if (alive!=i) s_cpuGrains[alive]=s_cpuGrains[i];
            alive++;
        }
    }
    s_cpuGrainCount=alive;
}

static void GranularSim_DrawCpuFallback(Camera3D camera, const GranularMaterialProfile *fallbackMat)
{
    if (s_cpuGrainCount <= 0) return;
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, camera.up));
    Vector3 up = Vector3CrossProduct(right, forward);
    Vector3 keyLight = Vector3Normalize((Vector3){0.42f, 0.82f, 0.39f});

    rlDisableBackfaceCulling();
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < s_cpuGrainCount; i++) {
        const GranularGrainState *g = &s_cpuGrains[i];
        if (g->lifetime <= 0.0f) continue;

        const GranularMaterialProfile *gm = GranularSim_GetMaterialProfile((GranularMaterialId)g->materialId);
        if (!gm) gm = fallbackMat;

        float lifeAlpha = g->lifetime < 0.35f ? (g->lifetime / 0.35f) : 1.0f;
        float ao = 1.0f - 0.50f * Clamp(g->contactAO, 0.0f, 1.0f);
        unsigned char alpha = (unsigned char)(255.0f * lifeAlpha);
        float s0 = g->seed;
        float s1 = fmodf(s0 * 17.31f, 1.0f);
        float s2 = fmodf(s0 * 29.73f, 1.0f);

        if (gm->morphology == GRANULAR_MORPH_PLANAR_LAMINA) {
            // 3D tumbling & fluttering botanical leaf / petal blade
            bool resting = (g->flags == 1u);
            float r = g->radius * 1.95f * (0.82f + 0.38f * s1);
            float yaw = s0 * 6.2831853f + (resting ? 0.0f : s_simElapsedTime * (2.5f + 3.5f * s1));
            float pitch = resting ? 0.08f * sinf(s0 * 41.0f) : (s_simElapsedTime * (3.2f + 4.8f * s2) + s0 * 6.283f);
            float roll = resting ? 0.08f * cosf(s0 * 29.0f) : sinf(s_simElapsedTime * 4.5f + s0 * 19.0f) * 0.85f;

            float cy = cosf(yaw), sy = sinf(yaw);
            float cp = cosf(pitch), sp = sinf(pitch);
            float cr = cosf(roll), sr = sinf(roll);

            Vector3 lFwd = {cy * cp, sp, sy * cp};
            Vector3 lUp  = {-sy * sr - cy * sp * cr, cp * cr, cy * sr - sy * sp * cr};
            Vector3 lRight = Vector3Normalize(Vector3CrossProduct(lUp, lFwd));

            float nDotL = fabsf(Vector3DotProduct(lUp, keyLight));
            float shade = (0.45f + 0.55f * nDotL) * ao;
            bool isPetal = (g->materialId == GRANULAR_MAT_FLOWER_PETAL);
            float wScale = isPetal ? 0.68f : 0.48f;

            Color cBase = ColorLerp(gm->shadowColor, gm->baseColor, shade);
            if (g->materialId == GRANULAR_MAT_DRY_LEAF) {
                Color autumnGold = {214, 158, 46, 255};
                cBase = ColorLerp(cBase, autumnGold, s2 * 0.55f);
            }
            Color cTip = ColorLerp(cBase, gm->highlightColor, 0.32f);
            Color cMid = ColorLerp(cBase, gm->highlightColor, 0.45f);
            cBase.a = cTip.a = cMid.a = alpha;

            Vector3 pBase = Vector3Subtract(g->position, Vector3Scale(lFwd, r * 0.85f));
            Vector3 pTip  = Vector3Add(g->position, Vector3Scale(lFwd, r * 0.95f));
            Vector3 pMid  = Vector3Add(g->position, Vector3Scale(lUp, r * 0.08f));
            Vector3 pL    = Vector3Subtract(g->position, Vector3Scale(lRight, r * wScale));
            Vector3 pR    = Vector3Add(g->position, Vector3Scale(lRight, r * wScale));
            if (isPetal) {
                Vector3 tipOff = Vector3Scale(lFwd, r * 0.25f);
                pL = Vector3Add(pL, tipOff);
                pR = Vector3Add(pR, tipOff);
            }

            // 4-triangle folded leaf/petal silhouette
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pBase.x, pBase.y, pBase.z);
            rlColor4ub(cMid.r,  cMid.g,  cMid.b,  alpha); rlVertex3f(pMid.x,  pMid.y,  pMid.z);
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pL.x,    pL.y,    pL.z);

            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pBase.x, pBase.y, pBase.z);
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pR.x,    pR.y,    pR.z);
            rlColor4ub(cMid.r,  cMid.g,  cMid.b,  alpha); rlVertex3f(pMid.x,  pMid.y,  pMid.z);

            rlColor4ub(cMid.r,  cMid.g,  cMid.b,  alpha); rlVertex3f(pMid.x,  pMid.y,  pMid.z);
            rlColor4ub(cTip.r,  cTip.g,  cTip.b,  alpha); rlVertex3f(pTip.x,  pTip.y,  pTip.z);
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pL.x,    pL.y,    pL.z);

            rlColor4ub(cMid.r,  cMid.g,  cMid.b,  alpha); rlVertex3f(pMid.x,  pMid.y,  pMid.z);
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pR.x,    pR.y,    pR.z);
            rlColor4ub(cTip.r,  cTip.g,  cTip.b,  alpha); rlVertex3f(pTip.x,  pTip.y,  pTip.z);
        } else if (gm->morphology == GRANULAR_MORPH_ELONGATED_TWIG) {
            // Elongated woody branch segment
            float r = g->radius * 1.9f * (0.85f + 0.35f * s1);
            float spd = Vector3Length(g->velocity);
            Vector3 dir = spd > 0.2f ? Vector3Scale(g->velocity, 1.0f / spd)
                                     : (Vector3){cosf(s0 * 6.283f), 0.04f, sinf(s0 * 6.283f)};
            Vector3 side = Vector3Normalize(Vector3CrossProduct(dir, up));
            if (Vector3LengthSqr(side) < 0.01f) side = right;

            Color cDark = ColorLerp(gm->shadowColor, gm->baseColor, 0.35f * ao);
            Color cLit  = ColorLerp(gm->baseColor, gm->highlightColor, 0.25f * ao);
            cDark.a = cLit.a = alpha;

            Vector3 a = Vector3Subtract(g->position, Vector3Scale(dir, r * 1.15f));
            Vector3 b = Vector3Add(g->position, Vector3Scale(dir, r * 1.15f));
            Vector3 w = Vector3Scale(side, r * 0.18f);

            Vector3 p0 = Vector3Subtract(a, w), p1 = Vector3Add(a, w);
            Vector3 p2 = Vector3Add(b, w),      p3 = Vector3Subtract(b, w);
            rlColor4ub(cDark.r, cDark.g, cDark.b, alpha); rlVertex3f(p0.x, p0.y, p0.z);
            rlColor4ub(cLit.r,  cLit.g,  cLit.b,  alpha); rlVertex3f(p1.x, p1.y, p1.z);
            rlColor4ub(cLit.r,  cLit.g,  cLit.b,  alpha); rlVertex3f(p2.x, p2.y, p2.z);
            rlColor4ub(cDark.r, cDark.g, cDark.b, alpha); rlVertex3f(p0.x, p0.y, p0.z);
            rlColor4ub(cLit.r,  cLit.g,  cLit.b,  alpha); rlVertex3f(p2.x, p2.y, p2.z);
            rlColor4ub(cDark.r, cDark.g, cDark.b, alpha); rlVertex3f(p3.x, p3.y, p3.z);
        } else if (gm->morphology == GRANULAR_MORPH_CRYSTAL_SHARD ||
                   gm->morphology == GRANULAR_MORPH_METAL_SHARD ||
                   gm->morphology == GRANULAR_MORPH_SHALE_SLAB) {
            // Faceted 3D-shaded diamond/crystal, metallic blade, or flat fractured shale slab
            float r = g->radius * (gm->morphology == GRANULAR_MORPH_METAL_SHARD ? 1.85f
                                 : (gm->morphology == GRANULAR_MORPH_SHALE_SLAB ? 1.55f : 1.65f))
                    * (0.85f + 0.35f * s1);
            float ang = s0 * 6.2831853f + ((g->flags == 1u) ? 0.0f : s_simElapsedTime * (3.5f + 4.5f * s2));
            Vector3 ax = Vector3Add(Vector3Scale(right, cosf(ang)), Vector3Scale(up, sinf(ang)));
            Vector3 ay = Vector3Subtract(Vector3Scale(up, cosf(ang)), Vector3Scale(right, sinf(ang)));

            Color cShad = gm->shadowColor;
            Color cBase = gm->baseColor;
            Color cHigh = gm->highlightColor;
            float wFrac = gm->morphology == GRANULAR_MORPH_METAL_SHARD ? 0.42f : 0.55f;
            Vector3 pT = Vector3Add(g->position, Vector3Scale(ay, r * 1.25f));
            Vector3 pB = Vector3Subtract(g->position, Vector3Scale(ay, r * 1.25f));
            Vector3 pL = Vector3Subtract(g->position, Vector3Scale(ax, r * wFrac));
            Vector3 pR = Vector3Add(g->position, Vector3Scale(ax, r * wFrac));

            rlColor4ub(cHigh.r, cHigh.g, cHigh.b, alpha); rlVertex3f(pT.x, pT.y, pT.z);
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pL.x, pL.y, pL.z);
            rlColor4ub(cShad.r, cShad.g, cShad.b, alpha); rlVertex3f(pB.x, pB.y, pB.z);

            rlColor4ub(cHigh.r, cHigh.g, cHigh.b, alpha); rlVertex3f(pT.x, pT.y, pT.z);
            rlColor4ub(cShad.r, cShad.g, cShad.b, alpha); rlVertex3f(pB.x, pB.y, pB.z);
            rlColor4ub(cBase.r, cBase.g, cBase.b, alpha); rlVertex3f(pR.x, pR.y, pR.z);
        } else {
            // Angular clod / fine continuum: faceted irregular pentagon
            float r = g->radius * 1.45f * (0.80f + 0.40f * s1);
            Color cCore = ColorLerp(gm->shadowColor, gm->baseColor, 0.40f + 0.60f * ao);
            Color cEdge = ColorLerp(gm->shadowColor, gm->baseColor, 0.20f + 0.50f * ao);
            float baseAng = s0 * 6.2831853f;
            Vector3 pts[5];
            for (int k = 0; k < 5; k++) {
                float a = baseAng + (float)k * 1.256637f;
                float rk = r * (0.78f + 0.35f * fmodf(s0 * (float)(k * 13 + 7), 1.0f));
                pts[k] = Vector3Add(g->position, Vector3Add(Vector3Scale(right, cosf(a) * rk),
                                                            Vector3Scale(up, sinf(a) * rk)));
            }
            for (int k = 0; k < 5; k++) {
                int kn = (k + 1) % 5;
                rlColor4ub(cCore.r, cCore.g, cCore.b, alpha); rlVertex3f(g->position.x, g->position.y, g->position.z);
                rlColor4ub(cEdge.r, cEdge.g, cEdge.b, alpha); rlVertex3f(pts[k].x, pts[k].y, pts[k].z);
                rlColor4ub(cEdge.r, cEdge.g, cEdge.b, alpha); rlVertex3f(pts[kn].x, pts[kn].y, pts[kn].z);
            }
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
}

void GranularSim_DrawBody(Camera3D camera)
{
    int active = GranularSim_GetActiveCount();
    if (active <= 0 && (s_mapBedCount <= 0 || s_bedWake)) return;

    const GranularMaterialProfile *mat = GranularSim_GetMaterialProfile(s_activeMatId);
    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, true);
    if (scope.active) {
        if (s_usingGpu && GranularGpu_IsAvailable()) {
            GranularGpu_DrawBody(camera, mat);
        } else if (active > 0) {
            GranularSim_DrawCpuFallback(camera, mat);
        }
        VFXRender_EndDraw(&scope);
    }
}

void GranularSim_DrawShadowPass(void)
{
    if (!s_granularInit) return;
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_DrawShadowPass();
    }
}

void GranularSim_ClearMapBed(void)
{
    s_mapBedCount = 0;
    s_bedWake = NULL;
    s_bedWakeCtx = NULL;
    for (int i = 0; i < GRANULAR_BED_GRID_DIM * GRANULAR_BED_GRID_DIM; i++) {
        s_bedCellHead[i] = -1;
    }
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        GranularGpu_ClearBed();
    }
}

int GranularSim_GetMapBedCount(void)
{
    return s_mapBedCount;
}

int GranularSim_SeedMapBedFromGrains(const GranularGrainState *grains, int count)
{
    return GranularSim_SeedExternalMapBed(grains, count, NULL, NULL);
}

int GranularSim_SeedExternalMapBed(const GranularGrainState *grains, int count,
                                   GranularBedWakeFn onWake, void *ctx)
{
    if (!s_granularInit) GranularSim_Init();
    if (!grains || count <= 0) {
        GranularSim_ClearMapBed();
        return 0;
    }
    if (count > GRANULAR_MAP_BED_MAX) count = GRANULAR_MAP_BED_MAX;

    for(int i=0;i<count;i++) {
        GranularGrainState check=grains[i];
        if (check.lifetime<=0.0f) check.lifetime=999.0f;
        if(!Granular_IsValidGrain(&check)) return 0;
    }
    float minX = grains[0].position.x, maxX = grains[0].position.x;
    float minZ = grains[0].position.z, maxZ = grains[0].position.z;
    for (int i = 1; i < count; i++) {
        float x = grains[i].position.x;
        float z = grains[i].position.z;
        if (x < minX) minX = x; else if (x > maxX) maxX = x;
        if (z < minZ) minZ = z; else if (z > maxZ) maxZ = z;
    }

    float spanX = maxX - minX;
    float spanZ = maxZ - minZ;
    float maxSpan = (spanX > spanZ) ? spanX : spanZ;
    if (!isfinite(maxSpan)) return 0;
    s_bedMinX = minX - 0.5f;
    s_bedMinZ = minZ - 0.5f;
    s_bedCellSpan = (maxSpan + 1.0f) / (float)GRANULAR_BED_GRID_DIM;
    if (s_bedCellSpan < 0.25f) s_bedCellSpan = 0.25f;

    for (int i = 0; i < GRANULAR_BED_GRID_DIM * GRANULAR_BED_GRID_DIM; i++) {
        s_bedCellHead[i] = -1;
    }

    for (int i = 0; i < count; i++) {
        s_mapBed[i] = grains[i];
        if (s_mapBed[i].lifetime <= 0.0f) s_mapBed[i].lifetime = 999.0f;
        s_mapBed[i].owner = 0;

        int cx = (int)floorf((s_mapBed[i].position.x - s_bedMinX) / s_bedCellSpan);
        int cz = (int)floorf((s_mapBed[i].position.z - s_bedMinZ) / s_bedCellSpan);
        if (cx < 0) cx = 0; else if (cx >= GRANULAR_BED_GRID_DIM) cx = GRANULAR_BED_GRID_DIM - 1;
        if (cz < 0) cz = 0; else if (cz >= GRANULAR_BED_GRID_DIM) cz = GRANULAR_BED_GRID_DIM - 1;
        int cell = cz * GRANULAR_BED_GRID_DIM + cx;
        s_bedNext[i] = s_bedCellHead[cell];
        s_bedCellHead[cell] = i;
    }

    s_mapBedCount = count;
    s_bedWake = onWake;
    s_bedWakeCtx = onWake ? ctx : NULL;
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        // The bed SSBO drives both the visible pass and the shadow pass.
        if (onWake) GranularGpu_ClearBed();
        else GranularGpu_UploadBed(s_mapBed, s_mapBedCount);
    }
    return count;
}

int GranularSim_SeedMapBed(Vector3 center, float radius, int count,
                            const GranularMaterialId *mats, int matCount,
                            unsigned int seed)
{
    if (!s_granularInit) GranularSim_Init();
    if (count <= 0 || !Granular_IsFiniteVec(center) || !isfinite(radius) || radius <= 0.1f) return 0;
    if (count > GRANULAR_MAP_BED_MAX) count = GRANULAR_MAP_BED_MAX;

    static const GranularMaterialId kDefaultMats[5] = {
        GRANULAR_MAT_DRY_LEAF,
        GRANULAR_MAT_FRESH_LEAF,
        GRANULAR_MAT_DRY_TWIG,
        GRANULAR_MAT_COARSE_GRAVEL,
        GRANULAR_MAT_LOESS_SOIL
    };
    const GranularMaterialId *useMats = (mats && matCount > 0) ? mats : kDefaultMats;
    int useMatCount = (mats && matCount > 0) ? matCount : 5;

    static GranularGrainState s_seedBuf[GRANULAR_MAP_BED_MAX];
    for (int i = 0; i < count; i++) {
        unsigned int h = (unsigned int)i * 747796405u + seed * 2891336453u + 17u;
        float u0 = GranularSim_Hash01(h + 1u);
        float u1 = GranularSim_Hash01(h + 2u);
        float u2 = GranularSim_Hash01(h + 3u);
        float u3 = GranularSim_Hash01(h + 4u);

        float ang = u0 * 6.2831853f;
        float r = sqrtf(u1) * radius;
        float x = center.x + cosf(ang) * r;
        float z = center.z + sinf(ang) * r;
#if !defined(CORE_GRANULAR_HEADLESS_TEST)
        float y = MapManager_GetGroundHeightAt(x, z) + 0.014f;
#else
        float y = center.y + 0.014f;
#endif
        GranularMaterialId mId = useMats[(int)(u2 * (float)useMatCount) % useMatCount];
        float grainR = 0.024f + 0.016f * u3;

        s_seedBuf[i] = (GranularGrainState){
            .position = {x, y, z},
            .velocity = {0.0f, 0.0f, 0.0f},
            .radius = grainR,
            .lifetime = 999.0f,
            .seed = u3,
            .materialId = (uint32_t)mId
        };
    }

    return GranularSim_SeedMapBedFromGrains(s_seedBuf, count);
}

int GranularSim_WakeMapBedNear(Vector3 center, float radius, Vector3 impulse)
{
    if (s_mapBedCount<=0 || !isfinite(radius) || radius<=0.05f ||
        !Granular_IsFiniteVec(center) || !Granular_IsFiniteVec(impulse)) return 0;
    /* Use double and clamp before converting to int: huge/negative coordinates
     * cannot overflow the cast even when the query is entirely outside. */
    double x0=((double)center.x-radius-s_bedMinX)/s_bedCellSpan;
    double x1=((double)center.x+radius-s_bedMinX)/s_bedCellSpan;
    double z0=((double)center.z-radius-s_bedMinZ)/s_bedCellSpan;
    double z1=((double)center.z+radius-s_bedMinZ)/s_bedCellSpan;
    if(x1<0 || z1<0 || x0>=GRANULAR_BED_GRID_DIM || z0>=GRANULAR_BED_GRID_DIM) return 0;
    int minCx=(int)fmax(0.0,x0), maxCx=(int)fmin(GRANULAR_BED_GRID_DIM-1,x1);
    int minCz=(int)fmax(0.0,z0), maxCz=(int)fmin(GRANULAR_BED_GRID_DIM-1,z1);

    enum { MAX_WAKE_BATCH = 64 };
    int budget = GranularSim_GetAvailableCount();
    if(budget<=0) return 0;
    if(budget>MAX_WAKE_BATCH) budget=MAX_WAKE_BATCH;
    GranularGrainState woken[MAX_WAKE_BATCH];
    int wokenIdx[MAX_WAKE_BATCH];
    int *links[MAX_WAKE_BATCH];
    int wokenCount = 0;
    double r2 = (double)radius * radius;

    for (int cz = minCz; cz <= maxCz && wokenCount < budget; cz++) {
        for (int cx = minCx; cx <= maxCx && wokenCount < budget; cx++) {
            int *link = &s_bedCellHead[cz * GRANULAR_BED_GRID_DIM + cx];
            while (*link >= 0 && wokenCount < budget) {
                int idx = *link;
                double dx = (double)s_mapBed[idx].position.x - center.x;
                double dz = (double)s_mapBed[idx].position.z - center.z;
                if (dx * dx + dz * dz <= r2) {
                    woken[wokenCount] = s_mapBed[idx];
                    woken[wokenCount].velocity = (Vector3){
                        impulse.x + (s_mapBed[idx].seed - 0.5f) * 1.4f,
                        fmaxf(impulse.y, 1.4f) + s_mapBed[idx].seed * 1.2f,
                        impulse.z + (0.5f - s_mapBed[idx].seed) * 1.4f
                    };
                    woken[wokenCount].lifetime = 5.0f;
                    woken[wokenCount].flags=0u;
                    links[wokenCount] = link;
                    wokenIdx[wokenCount] = idx;
                    wokenCount++;
                }
                link = &s_bedNext[idx];
            }
        }
    }

    if(wokenCount<=0) return 0;
    int accepted=GranularSim_AppendCluster(woken,wokenCount,center,(Vector3){0,1,0});
    if(accepted<0) accepted=0;
    if(accepted>wokenCount) accepted=wokenCount;
    /* Remove only accepted sleepers from the spatial index. Walk backwards
     * so adjacent removals splice through one another. Original indices stay
     * valid for renderer ownership and callbacks. */
    for (int i = accepted - 1; i >= 0; i--) *links[i] = s_bedNext[wokenIdx[i]];
    if (accepted > 0) {
        if (s_bedWake) s_bedWake(s_bedWakeCtx, wokenIdx, accepted);
        else if (s_usingGpu && GranularGpu_IsAvailable()) GranularGpu_HideBedIndices(wokenIdx, accepted);
    }
    return accepted;
}

int GranularSim_GetActiveCount(void)
{
    if (s_usingGpu && GranularGpu_IsAvailable()) {
        return GranularGpu_GetGrainCount();
    }
    return s_cpuGrainCount;
}

GranularSimStats GranularSim_GetStats(void)
{
    int count = GranularSim_GetActiveCount();
    return (GranularSimStats){
        .active = count > 0,
        .activeCount = count,
        .usingGpuBackend = s_usingGpu && GranularGpu_IsAvailable(),
        .totalShearWork = s_totalShearWork
    };
}
