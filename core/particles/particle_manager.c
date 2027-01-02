#include "core/particles/particle_manager.h"

#include "core/particles/gpu/particle_gpu_legacy.h"
#include "core/particles/particle_field_capabilities.h"
#include "rlgl.h"
#include "raymath.h"
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <math.h>

typedef struct ParticleEmitterRuntime {
    bool active, gpu, warned;
    int ownerId;
    ParticleEmitterStatus status, routeStatus;
    ParticleEmitterDesc desc;
} ParticleEmitterRuntime;

static ParticleEmitterRuntime s_emitters[PARTICLE_MANAGER_MAX_EMITTERS];
static ParticleGPUCaps s_caps;
static ParticleManagerStats s_stats;
static bool s_initialized;
static int s_nextOwnerId = 1;

/* The renderer stores owner IDs in float lanes. Never recycle a live or
 * retired stream ID, and stop before consecutive integers lose precision. */
#define PARTICLE_OWNER_MAX 16777215
static int s_epochFirstOwner = 1;
typedef char ParticleOwnerHandleFitsInt[(INT_MAX / PARTICLE_MANAGER_MAX_EMITTERS >= PARTICLE_OWNER_MAX) ? 1 : -1];

static int ParticleManager_NextOwnerId(void)
{
    if (s_nextOwnerId > PARTICLE_OWNER_MAX) return 0;
    return s_nextOwnerId++;
}

static ParticleEmitterRuntime *ParticleManager_FindEmitter(ParticleEmitterHandle handle)
{
    if (!s_initialized || handle < 0) return NULL;
    int slot = handle % PARTICLE_MANAGER_MAX_EMITTERS;
    ParticleEmitterRuntime *e = &s_emitters[slot];
    return e->active && e->ownerId == handle / PARTICLE_MANAGER_MAX_EMITTERS ? e : NULL;
}

static void ParticleManager_Increment(int *value)
{
    if (*value < INT_MAX) ++*value;
}

static bool ParticleManager_RequiresCpuFacing(const ParticleConfig *particle)
{
    /* The instanced shader cannot rotate, flip or draw a second plane. */
    return particle->render.facingMode == VFX_FACING_CROSS_BILLBOARD ||
           particle->render.facingMode == VFX_FACING_GROUND_PLANE ||
           particle->rotation != 0.0f || particle->angularVelocity != 0.0f ||
           particle->spriteFlipX || particle->spriteFlipY ||
           (particle->render.facingAspect > 0.0f && particle->render.facingAspect != 1.0f);
}

#include "core/particles/particle_motion_capabilities.h"

/* The GPU billboard backend owns one shared draw texture: DefaultSprite.
 * It cannot silently replace an authored texture without also replacing that
 * texture's colour language (the default sprite has an orange rim). Keep
 * custom-texture particles on the CPU path, which binds their texture per
 * particle and therefore preserves the element palette. */
static bool ParticleManager_RequiresCpuTexture(const ParticleConfig *particle)
{
    return particle->render.texture.id != 0 &&
           particle->render.texture.id != ParticleSystem_DefaultSprite().id;
}

/* A textureless billboard selects the shared default material. Its RGB owns
 * the white-core/orange-rim structure; particle authoring still controls alpha
 * and lifetime. Gradients are explicit colour treatments, not defaults. */
static Color ParticleManager_DefaultSpriteColor(Color color, bool defaultSprite)
{
    if (defaultSprite)
        color.r = color.g = color.b = 255;
    return color;
}

static bool ParticleManager_ApplySource(ParticleEmitterRuntime *emitter,
                                        ParticleConfig *particle)
{
    if (Emission_ApplyParticleSource(&emitter->desc.source, particle)) return true;
    if (!emitter->warned) {
        emitter->warned = true;
        TraceLog(LOG_WARNING, "ParticleManager: emitter '%s' has an invalid mesh source",
                 emitter->desc.debugName ? emitter->desc.debugName : "unnamed");
    }
    return false;
}

static bool ParticleManager_GPUCanRun(unsigned int modules)
{
    const unsigned int cpuOnly = PARTICLE_MODULE_GAMEPLAY_CALLBACK | PARTICLE_MODULE_GAMEPLAY_COLLISION |
                                 PARTICLE_MODULE_LEGACY_COMPAT;
    return s_caps.computeShader && s_caps.storageBuffer && (modules & cpuOnly) == 0;
}

static VFXResolvedAppearance ParticleManager_ResolveAppearance(const ParticleConfig *p)
{
    return VFXAppearance_Resolve(
        p->render.appearance,
        (VFXResolvedAppearance){
            .surface = (VFXSurfaceMode)p->render.blendMode,
            .contrast = p->render.contrastProfile,
            .bodyOpacity = p->render.blendMode == VFX_BLEND_ALPHA ? 1.0f : 0.0f,
            .emissionIntensity = p->render.emissiveBoost > 0.0f
                                     ? p->render.emissiveBoost : 1.0f,
            .emissionThreshold = 1.0f,
            .unlit = p->render.unlit != 0
        });
}

static void ParticleManager_RefreshStats(void)
{
    int cpu = 0, max = 0;
    ParticleSystem_GetStats(&cpu, &max);
    (void)max;
    s_stats.activeCpuParticles = cpu;
    s_stats.activeGpuParticles = GpuParticleSystem_ActiveCount();
}

void ParticleManager_Init(void)
{
    if (s_initialized) return;
    memset(s_emitters, 0, sizeof(s_emitters));
    memset(&s_stats, 0, sizeof(s_stats));
    s_epochFirstOwner = s_nextOwnerId;
    InitParticleSystem();
    GpuParticleSystem_Init();
    /* Probe once, after renderer/backend initialization. The compute system
     * already validates shader/buffer creation, so these are usable caps. */
    s_caps.computeShader = GpuParticleSystem_IsComputeActive();
    s_caps.storageBuffer = s_caps.computeShader;
    s_caps.indirectDraw = false; /* current raylib stream uses instanced draw */
    s_caps.instancing = s_caps.computeShader;
    s_caps.maxWorkGroupSize = s_caps.computeShader ? 256 : 0;
    s_caps.maxStorageBufferBytes = s_caps.computeShader
                                       ? MAX_GPU_PARTICLES * GPU_PARTICLE_DATA_STRIDE_BYTES : 0;
    s_initialized = true;
}

void ParticleManager_Unload(void)
{
    if (!s_initialized) return;
    GpuParticleSystem_Unload();
    UnloadParticleSystem();
    memset(s_emitters, 0, sizeof(s_emitters));
    memset(&s_caps, 0, sizeof(s_caps));
    memset(&s_stats, 0, sizeof(s_stats));
    s_initialized = false;
}

const ParticleGPUCaps *ParticleSystem_GetGPUCaps(void) { return &s_caps; }

static bool ParticleManager_CpuCanRun(const ParticleEmitterRuntime *e,
                                      const ParticleConfig *p)
{
    return !(e->desc.moduleFlags & PARTICLE_MODULE_VECTOR_FIELD) &&
           ParticleField_CpuSupported(p->forceField) &&
           (!p->travelPath || ParticleField_CpuSupported(p->travelPath->arrivalForceField));
}

static bool ParticleManager_HasChildEvents(const ParticleConfig *p)
{
    return p->onDeathEmitCount > 0 || p->onLiveEmitRate > 0 ||
           p->onCollisionEmitCount > 0 || p->onTargetEmitCount > 0;
}

/* The legacy backend actually draws billboards, not meshes, ribbons, atlas
 * animation or packed volume materials. Keep feature gates identical for all
 * emission entry points. Spatial Motion exposes explicit blend buckets. */
static bool ParticleManager_GpuConfigSupported(const ParticleEmitterRuntime *e,
                                                const ParticleConfig *p,
                                                VFXResolvedAppearance appearance)
{
    if (e->desc.renderMode == PARTICLE_RENDER_MESH || e->desc.renderMode == PARTICLE_RENDER_RIBBON ||
        p->render.volumeSheet || p->render.sixWayLighting || p->render.smokeSheet ||
        p->render.meshModel.meshCount > 0 || p->render.trailLength > 0 ||
        p->spriteAnim || p->gradient || p->radiusCurve || p->speedCurve ||
        p->alphaCurve || p->emissiveCurve || p->followTarget ||
        (e->desc.renderMode != PARTICLE_RENDER_SURFACE_INPUT && ParticleManager_RequiresCpuFacing(p)) ||
        ParticleMotion_RequiresCpuDynamics(p) || ParticleManager_RequiresCpuTexture(p)) return false;
    if (e->desc.renderMode == PARTICLE_RENDER_SURFACE_INPUT &&
        (ParticleManager_HasChildEvents(p) || !GpuParticleSystem_CanCaptureSurface())) return false;
    if (p->render.appearance != VFX_APPEARANCE_INHERIT &&
        appearance.surface != VFX_SURFACE_ADDITIVE && appearance.surface != VFX_SURFACE_PREMULTIPLIED) return false;
    if (!p->physics.spatialMotionOnly && e->desc.renderMode != PARTICLE_RENDER_SURFACE_INPUT &&
        appearance.surface != VFX_SURFACE_ADDITIVE) return false;
    return true;
}

ParticleEmitterHandle ParticleManager_CreateEmitter(const ParticleEmitterDesc *desc)
{
    if (!s_initialized || !desc || desc->simulationPolicy < PARTICLE_SIM_AUTO ||
        desc->simulationPolicy > PARTICLE_SIM_GPU_ONLY || desc->renderMode < PARTICLE_RENDER_BILLBOARD ||
        desc->renderMode > PARTICLE_RENDER_SURFACE_INPUT) return PARTICLE_EMITTER_INVALID;
    for (int i = 0; i < PARTICLE_MANAGER_MAX_EMITTERS; ++i) {
        ParticleEmitterRuntime *e = &s_emitters[i];
        if (e->active) continue;
        int owner = ParticleManager_NextOwnerId();
        if (!owner) return PARTICLE_EMITTER_INVALID;
        memset(e, 0, sizeof(*e));
        e->active = true; e->ownerId = owner; e->desc = *desc;
        ParticleConfig *p = &e->desc.particle;
        ParticleConfig_Unify(p);
        if (p->travelPath) e->desc.moduleFlags |= PARTICLE_MODULE_PATH_FOLLOW;
        bool gpuOK = false;
        bool gpuAvailable = s_caps.computeShader && s_caps.storageBuffer;
        if (e->desc.simulationPolicy != PARTICLE_SIM_CPU_ONLY && ParticleManager_GPUCanRun(e->desc.moduleFlags)) {
            gpuOK = ParticleManager_GpuConfigSupported(e, p, ParticleManager_ResolveAppearance(p));
            if (gpuOK && ParticleManager_HasChildEvents(p) && !EmissionGpu_Init()) gpuOK = false;
        }
        e->gpu = gpuOK;
        e->status = PARTICLE_EMITTER_OK;
        if (e->desc.simulationPolicy == PARTICLE_SIM_GPU_ONLY && !gpuOK) {
            e->status = gpuAvailable ? PARTICLE_EMITTER_UNSUPPORTED_MODULE : PARTICLE_EMITTER_GPU_UNAVAILABLE;
            ParticleManager_Increment(&s_stats.rejectedGpuOnlyEmitters);
        } else if (!e->gpu && !ParticleManager_CpuCanRun(e,p)) {
            e->status = PARTICLE_EMITTER_UNSUPPORTED_MODULE;
        } else if (e->desc.simulationPolicy == PARTICLE_SIM_AUTO && !gpuOK && e->desc.moduleFlags) {
            ParticleManager_Increment(&s_stats.fallbackCount);
        }
        e->routeStatus = e->status;
        if (p->physics.spatialMotionOnly && getenv("WUXING_PARTICLE_MOTION_TRACE"))
            TraceLog(LOG_INFO,"PARTICLE_MOTION: %s backend=%s compute=%d",
                e->desc.debugName?e->desc.debugName:"spatial",e->gpu?"GPU":"CPU",s_caps.computeShader);
        s_stats.emitterCount++;
        return owner * PARTICLE_MANAGER_MAX_EMITTERS + i;
    }
    return PARTICLE_EMITTER_INVALID;
}

void ParticleManager_DestroyEmitter(ParticleEmitterHandle handle)
{
    ParticleEmitterRuntime *e = ParticleManager_FindEmitter(handle);
    if (!e) return;
    e->active = false;
    if (s_stats.emitterCount > 0) s_stats.emitterCount--;
}

static bool ParticleManager_TryGpu(ParticleEmitterRuntime *e, const ParticleConfig *p,
                                    VFXResolvedAppearance appearance)
{
    bool defaultSpriteColors = p->render.texture.id == 0 && p->render.gradient == NULL;
    VFXContrastLayer layer = (appearance.surface == VFX_SURFACE_ADDITIVE ||
                              appearance.surface == VFX_SURFACE_PREMULTIPLIED)
                                 ? VFX_CONTRAST_EMISSION : VFX_CONTRAST_BODY;
    float boost = appearance.emissionIntensity > 0.0f ? appearance.emissionIntensity : 1.0f;
    if (layer == VFX_CONTRAST_EMISSION) boost = VFXContrast_ApplyEmissionIntensity(boost, appearance.contrast);
    return GpuParticleSystem_TrySpawn((GpuParticleConfig){ .position=p->position, .velocity=p->velocity, .emissionConfig=p,
                .colorStart=VFXContrast_ApplyColor(ParticleManager_DefaultSpriteColor(p->colorStart, defaultSpriteColors), appearance.contrast, layer),
                .colorEnd=VFXContrast_ApplyColor(ParticleManager_DefaultSpriteColor(p->colorEnd, defaultSpriteColors), appearance.contrast, layer), .radius=p->radius,
                .lifetime=p->lifetime, .forceField=p->forceField, .stretchStrength=(p->render.facingMode == VFX_FACING_VELOCITY && !(p->stretchStrength > 0.0f))
                                                        ? 0.05f : p->stretchStrength,
                .stretchMinSpeed=p->stretchMinSpeed, .collisionEnabled=p->collisionEnabled,
                .collisionElasticity=p->collisionElasticity, .collisionFloorY=p->collisionFloorY,
                .axisOrigin=p->forceAxisOrigin, .axisDir=p->forceAxisDir,
                .travelPath=p->travelPath, .onTargetEmit=p->onTargetEmit,
                .onTargetEmitCount=p->onTargetEmitCount,
                .emissiveBoost=boost, .windInfluence=p->windInfluence,
                .emitterId=e->ownerId,
                .renderMode=(int)e->desc.renderMode,
                .spatialMotionOnly=p->physics.spatialMotionOnly,
                .receiveMotionFields=p->physics.receiveMotionFields, .dynamics=p->physics.dynamics,
                .initialImpulseNs=p->physics.initialImpulseNs,
                .initialAccelerationMps2=p->physics.initialAccelerationMps2,
                .constantForceNewtons=p->physics.constantForceNewtons,
                .drag=p->drag, .blendMode=(int)appearance.surface });
}

/* A surface capture has exactly one backend. Never put fallback CPU samples
 * into a GPU stream (or vice versa). A temporary failure is retryable on the
 * next Emit call. For ordinary particles AUTO may still fall back individually. */
static bool ParticleManager_EmitOne(ParticleEmitterRuntime *e, const ParticleConfig *p,
                                    bool templateValidated)
{
    if (!(p->lifetime > 0.0f) || !isfinite(p->lifetime) ||
        !(p->radius > 0.0f) || !isfinite(p->radius) ||
        !isfinite(p->position.x) || !isfinite(p->position.y) || !isfinite(p->position.z) ||
        !isfinite(p->velocity.x) || !isfinite(p->velocity.y) || !isfinite(p->velocity.z)) {
        e->status = PARTICLE_EMITTER_UNSUPPORTED_MODULE;
        return false;
    }
    if (e->gpu) {
        VFXResolvedAppearance appearance = ParticleManager_ResolveAppearance(p);
        bool compatible = templateValidated || ParticleManager_GpuConfigSupported(e,p,appearance);
        if (compatible && !templateValidated && ParticleManager_HasChildEvents(p)) compatible = EmissionGpu_Init();
        if (compatible && ParticleManager_TryGpu(e,p,appearance)) return true;
        if (e->desc.simulationPolicy == PARTICLE_SIM_GPU_ONLY ||
            e->desc.renderMode == PARTICLE_RENDER_SURFACE_INPUT) {
            e->status = compatible ? PARTICLE_EMITTER_POOL_EXHAUSTED : PARTICLE_EMITTER_UNSUPPORTED_MODULE;
            return false;
        }
        if (!ParticleManager_CpuCanRun(e,p)) {
            e->status = PARTICLE_EMITTER_UNSUPPORTED_MODULE;
            return false;
        }
        ParticleManager_Increment(&s_stats.fallbackCount);
    } else if (!templateValidated && !ParticleManager_CpuCanRun(e,p)) {
        e->status = PARTICLE_EMITTER_UNSUPPORTED_MODULE;
        return false;
    }
    if (!ParticleSystem_TrySpawnCanonical(*p,e->ownerId,(int)e->desc.renderMode)) {
        e->status = ParticleField_CpuSupported(p->forceField) &&
            (!p->travelPath || ParticleField_CpuSupported(p->travelPath->arrivalForceField))
                ? PARTICLE_EMITTER_POOL_EXHAUSTED : PARTICLE_EMITTER_UNSUPPORTED_MODULE;
        return false;
    }
    return true;
}

static bool ParticleManager_BeginEmit(ParticleEmitterRuntime *e)
{
    if (!e) return false;
    e->status = e->routeStatus;
    if (e->routeStatus == PARTICLE_EMITTER_OK) return true;
    if (!e->warned) {
        TraceLog(LOG_WARNING,"ParticleManager: emitter '%s' rejected (%d)",
                 e->desc.debugName?e->desc.debugName:"unnamed",e->status);
        e->warned = true;
    }
    return false;
}

void ParticleManager_Emit(ParticleEmitterHandle handle, int count)
{
    ParticleEmitterRuntime *e = ParticleManager_FindEmitter(handle);
    if (count <= 0 || !ParticleManager_BeginEmit(e)) return;
    for (int i = 0; i < count; ++i) {
        ParticleConfig spawned = e->desc.particle;
        if (!ParticleManager_ApplySource(e,&spawned)) { e->status = PARTICLE_EMITTER_UNSUPPORTED_MODULE; break; }
        if (!ParticleManager_EmitOne(e,&spawned,true)) break;
    }
}

void ParticleManager_EmitBatch(ParticleEmitterHandle handle, const ParticleConfig *particles, int count)
{
    ParticleEmitterRuntime *e = ParticleManager_FindEmitter(handle);
    if (!particles || count <= 0 || !ParticleManager_BeginEmit(e)) return;
    for (int i = 0; i < count; ++i) {
        ParticleConfig canonical = particles[i];
        ParticleConfig_Unify(&canonical);
        if (!ParticleManager_EmitOne(e,&canonical,false)) break;
    }
}

ParticleEmitterStatus ParticleManager_GetEmitterStatus(ParticleEmitterHandle handle)
{
    ParticleEmitterRuntime *e = ParticleManager_FindEmitter(handle);
    return e ? e->status : PARTICLE_EMITTER_INVALID_HANDLE;
}

bool ParticleManager_GetSurfaceStream(ParticleEmitterHandle handle, ParticleRenderStream *outStream)
{
    ParticleEmitterRuntime *e = ParticleManager_FindEmitter(handle);
    if (!outStream || !e || e->desc.renderMode != PARTICLE_RENDER_SURFACE_INPUT ||
        e->routeStatus != PARTICLE_EMITTER_OK) return false;
    *outStream = (ParticleRenderStream){ e->desc.renderMode, e->gpu ? PARTICLE_RENDER_BACKEND_GPU : PARTICLE_RENDER_BACKEND_CPU, handle, e->ownerId, e };
    return true;
}

/* Retired streams may still draw their surviving particles, until Unload. */
static bool ParticleManager_ValidStream(const ParticleRenderStream *stream, ParticleRenderBackend backend)
{
    return s_initialized && stream && stream->mode == PARTICLE_RENDER_SURFACE_INPUT &&
        stream->backend == backend && stream->ownerId >= s_epochFirstOwner &&
        stream->ownerId < s_nextOwnerId && stream->emitter >= 0 &&
        stream->emitter / PARTICLE_MANAGER_MAX_EMITTERS == stream->ownerId;
}

int ParticleManager_CopySurfaceSamples(const ParticleRenderStream *stream, ParticleSurfaceSample *outSamples, int maxSamples)
{
    if (!outSamples || maxSamples <= 0 || !ParticleManager_ValidStream(stream,PARTICLE_RENDER_BACKEND_CPU)) return 0;
    return ParticleSystem_GetSurfaceSamples(stream->ownerId, outSamples, maxSamples);
}

bool ParticleManager_DrawSurfaceStream(const ParticleRenderStream *stream, Camera3D camera, Texture2D texture)
{
    if (!ParticleManager_ValidStream(stream,PARTICLE_RENDER_BACKEND_GPU)) return false;
    GpuParticleSystem_DrawSurfaceEmitter(camera, texture, stream->ownerId);
    return true;
}

bool ParticleManager_DrawSurfaceBackStream(const ParticleRenderStream *stream, Camera3D camera)
{
    if (!ParticleManager_ValidStream(stream,PARTICLE_RENDER_BACKEND_GPU)) return false;
    GpuParticleSystem_DrawSurfaceBackEmitter(camera, stream->ownerId);
    return true;
}


static bool ParticleManager_SurfaceRoutes(const ParticleSurfaceCaptureStream *streams,
                                          int count, GpuSurfaceRoute *routes)
{
    if (!streams || count <= 0 || count > PARTICLE_SURFACE_CAPTURE_MAX_STREAMS) return false;
    for (int i = 0; i < count; ++i) {
        if (!ParticleManager_ValidStream(&streams[i].stream,PARTICLE_RENDER_BACKEND_GPU) ||
            !isfinite(streams[i].materialId)) return false;
        routes[i] = (GpuSurfaceRoute){streams[i].stream.ownerId, streams[i].materialId};
    }
    return true;
}

bool ParticleManager_DrawSurfaceStreams(const ParticleSurfaceCaptureStream *streams,
                                        int count, Camera3D camera, Texture2D texture)
{
    GpuSurfaceRoute routes[PARTICLE_SURFACE_CAPTURE_MAX_STREAMS];
    if (!ParticleManager_SurfaceRoutes(streams, count, routes)) return false;
    return GpuParticleSystem_DrawSurfaceEmitters(camera, texture, routes, count);
}

bool ParticleManager_DrawSurfaceBackStreams(const ParticleSurfaceCaptureStream *streams,
                                            int count, Camera3D camera)
{
    GpuSurfaceRoute routes[PARTICLE_SURFACE_CAPTURE_MAX_STREAMS];
    if (!ParticleManager_SurfaceRoutes(streams, count, routes)) return false;
    return GpuParticleSystem_DrawSurfaceBackEmitters(camera, routes, count);
}

int ParticleManager_GetSurfaceCaptureInstanceCount(void)
{
    return GpuParticleSystem_GetSurfaceCaptureInstanceCount();
}

bool ParticleManager_IsForceFieldInUse(const ForceField *field)
{
    if (!s_initialized || !field) return false;
    return ParticleSystem_IsForceFieldInUse(field) ||
           GpuParticleSystem_IsForceFieldInUse(field);
}

void ParticleManager_SetSurfaceCaptureFrontDepth(Texture2D texture)
{
    GpuParticleSystem_SetSurfaceCaptureFrontDepth(texture);
}

int ParticleManager_CountSurfaceSamples(const ParticleRenderStream *stream)
{
    if (!ParticleManager_ValidStream(stream,PARTICLE_RENDER_BACKEND_CPU)) return 0;
    return ParticleSystem_CountSurfaceSamples(stream->ownerId);
}

int ParticleManager_CopySurfaceSamplesSpaced(const ParticleRenderStream *stream,
                                            ParticleSurfaceSample *samples, int maxSamples)
{
    if (!ParticleManager_ValidStream(stream,PARTICLE_RENDER_BACKEND_CPU)) return 0;
    if (!samples || maxSamples <= 0) return 0;
    return ParticleSystem_GetSurfaceSamplesSpaced(stream->ownerId, samples, maxSamples);
}

void ParticleManager_Update(float dt)
{
    if (!s_initialized || !isfinite(dt) || dt <= 0.0f) return;
    UpdateParticles(dt);
    GpuParticleSystem_Update(dt);
}
void ParticleManager_Draw(Camera3D c, Texture2D t)
{
    if (!s_initialized) return;

    // Each backend owns its blend state; compute buckets separate alpha bodies
    // from additive emission without downloading particle positions.
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    DrawParticles(c, t);
    rlDrawRenderBatchActive();
    BeginBlendMode(BLEND_ADDITIVE);
    GpuParticleSystem_Draw(c, ParticleSystem_DefaultSprite());
    rlDrawRenderBatchActive();
    EndBlendMode();
    rlEnableDepthMask();
    rlDrawRenderBatchActive();
}
void ParticleManager_DrawBody(Camera3D c, Texture2D t)
{
    if (!s_initialized) return;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    DrawParticlesBody(c, t);
    GpuParticleSystem_DrawLayer(c,ParticleSystem_DefaultSprite(),1);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}
void ParticleManager_DrawEmission(Camera3D c, Texture2D t)
{
    if (!s_initialized) return;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    DrawParticlesEmission(c, t);
    GpuParticleSystem_DrawLayer(c, ParticleSystem_DefaultSprite(),2);
    rlDrawRenderBatchActive();
    EndBlendMode();
    rlEnableDepthMask();
    rlDrawRenderBatchActive();
}
void ParticleManager_SpawnSurfaceOverlay(ParticleConfig config, int owner)
{
    if (s_initialized && owner > 0)
        ParticleSystem_SpawnFromEmitter(config, owner, PS_SURFACE_OVERLAY);
}

void ParticleManager_ClearSurfaceOverlay(int owner)
{
    if (s_initialized && owner > 0) ParticleSystem_ClearSurfaceOverlay(owner);
}

void ParticleManager_DrawSurfaceOverlays(Camera3D camera, Texture2D texture)
{
    if (s_initialized) ParticleSystem_DrawSurfaceOverlays(camera, texture);
}

bool ParticleManager_HasEmissionParticles(void)
{
    return s_initialized && (ParticleSystem_HasAdditiveParticles() || GpuParticleSystem_HasEmissionParticles());
}
void ParticleManager_GetStats(ParticleManagerStats *outStats) { if (!outStats) return; if (s_initialized) ParticleManager_RefreshStats(); *outStats = s_stats; }

void ParticleManager_SpawnCompatibility(ParticleConfig config)
{
    /* Legacy compatibility is unconditionally CPU. It needs neither an emitter
     * slot nor a surface owner ID, and must work while the emitter pool is full. */
    ParticleSystem_SpawnLegacy(config);
}
