#include "core/trails/trail_ribbon.h"
#include "core/trails/trail_ribbon_gpu.h"
#include "core/trails/trail_system.h"
#include "core/motion/motion_fields.h"
#include "core/wind/wind_system.h"
#include "core/resource_manager.h"
#include "core/vfx_render.h"
#include "raymath.h"
#include "rlgl.h"
#include <string.h>
#include <stdlib.h>

typedef struct {
    bool active, reserved;
    int trailId, gpuSlot;
    TrailRibbonConfig config;
    TrailRibbonState state;
    float pathDistanceM;
    float renderArc[TRAIL_RIBBON_MAX_NODES];
    MotionPathTransportState pathState[TRAIL_RIBBON_MAX_NODES];
    MotionReceiver receivers[TRAIL_RIBBON_MAX_NODES];
} ModernRibbon;

static ModernRibbon s_ribbons[TRAIL_RIBBON_GPU_CAPACITY];
/* O(1) direct lookup table mapping TrailEntity ID -> s_ribbons slot index (-1 = not a modern ribbon).
 * Eliminates ~400,000 linear scan loop iterations per frame in DrawTrailEntitiesLayer & UpdateTrailSystem. */
static short s_trailToRibbonSlot[MAX_TRAIL_PARTICLES];
static bool s_lookupInitialized = false;
static TrailAttachmentHandle s_ownedAttachments[TRAIL_ATTACHMENT_CAPACITY];
static float s_time;
static Shader s_cpuShader, s_cpuAppearanceShader;

static inline void EnsureLookupInitialized(void) {
    if (!s_lookupInitialized) {
        memset(s_trailToRibbonSlot, -1, sizeof(s_trailToRibbonSlot));
        s_lookupInitialized = true;
    }
}

static inline ModernRibbon *FindRibbon(int id) {
    if (!s_lookupInitialized || id < 0 || id >= MAX_TRAIL_PARTICLES) return NULL;
    short slot = s_trailToRibbonSlot[id];
    if (slot < 0 || slot >= TRAIL_RIBBON_GPU_CAPACITY) return NULL;
    ModernRibbon *r = &s_ribbons[slot];
    return (r->active && r->trailId == id) ? r : NULL;
}

TrailRibbonConfig TrailRibbon_Default(void) {
    TrailRibbonConfig c = {0};
    c.material = TrailRibbonMaterial_Default();
    c.nodeCount = 24;
    c.tailDirection = (Vector3){0, -1, 0};
    c.lengthM = 2.0f;
    c.widthM = 0.12f;
    c.lifetimeSec = 5.0f;
    c.color = (Color){255, 255, 255, 255};
    return c;
}

TrailAttachmentHandle TrailAttachment_Create(Matrix transform) {
    for (int i = 0; i < TRAIL_ATTACHMENT_CAPACITY; i++) {
        MotionFrameSnapshot snapshot;
        if (s_ownedAttachments[i] && !MotionFrame_Snapshot(s_ownedAttachments[i], (Vector3){0}, &snapshot))
            s_ownedAttachments[i] = 0;
        if (!s_ownedAttachments[i]) {
            TrailAttachmentHandle handle = MotionFrame_Create(transform);
            s_ownedAttachments[i] = handle;
            return handle;
        }
    }
    return 0;
}

bool TrailAttachment_Update(TrailAttachmentHandle handle, Matrix transform, float dt, bool discontinuity) {
    return MotionFrame_Update(handle, transform, dt, discontinuity);
}

void TrailAttachment_Destroy(TrailAttachmentHandle handle) {
    MotionFrame_Destroy(handle);
    for (int i = 0; i < TRAIL_ATTACHMENT_CAPACITY; i++)
        if (s_ownedAttachments[i] == handle) s_ownedAttachments[i] = 0;
}

static bool SampleAnchor(const ModernRibbon *r, TrailRibbonAnchor *anchor) {
    MotionFrameSnapshot s = {0};
    bool valid = MotionFrame_Snapshot(r->config.attachment, r->config.attachmentOffset, &s);
    if (!valid || !s.valid || !Field_FiniteVector(s.position) || !Field_FiniteVector(s.velocity)) {
        *anchor = (TrailRibbonAnchor){0};
        return false;
    }
    *anchor = (TrailRibbonAnchor){
        .previousPosition = s.previousPosition,
        .position = s.position,
        .velocity = s.velocity,
        .valid = s.valid,
        .discontinuity = s.discontinuity
    };
    return valid;
}

/* Single-pass O(N) history & cumulative arc-length synchronization (50% fewer sqrtf calls). */
static void CopyRenderHistory(ModernRibbon *r, TrailEntity *t) {
    int count = r->state.count;
    if (count < 1 || !t) return;
    if (t->historyCount > 0 && !r->config.pathTransport.field) {
        float stepDist = Vector3Distance(r->state.position[0], t->position);
        if (stepDist < 10.0f) t->laidDist += stepDist;
    }
    t->position = r->state.position[0];
    t->velocity = r->state.velocity[0];
    float odo = r->config.pathTransport.field ? r->pathDistanceM : t->laidDist;
    float cumDistFromHead = 0.0f;
    t->historyCount = count;
    t->historyHead = count - 1;
    for (int n = 0; n < count; n++) {
        if (n > 0) {
            cumDistFromHead += Vector3Distance(r->state.position[n - 1], r->state.position[n]);
        }
        int h = count - 1 - n;
        r->renderArc[n] = cumDistFromHead;
        t->nodeUV[h] = odo - cumDistFromHead;
        t->history[h] = r->state.position[n];
        t->nodeVelocity[h] = r->state.velocity[n];
    }
}

int TrailRibbon_Spawn(const TrailRibbonConfig *c) {
    EnsureLookupInitialized();
    if (!c || !isfinite(c->widthM) || c->widthM <= 0.0f || !isfinite(c->lifetimeSec) || c->lifetimeSec <= 0.0f ||
        c->backend < TRAIL_RIBBON_AUTO || c->backend > TRAIL_RIBBON_GPU_ONLY ||
        !isfinite(c->material.stretchCompliance) || c->material.stretchCompliance < 0.0f ||
        !isfinite(c->material.bendCompliance) || !Field_FiniteVector(c->attachmentOffset))
        return -1;
    if (!TrailRibbonAppearance_IsValid(&c->appearance)) return -1;
    // Preserve the float-lane validation without type-punning the profile.
    for (size_t i = 0; i + sizeof(float) <= sizeof(c->material.body); i += sizeof(float)) {
        float lane;
        memcpy(&lane, (const unsigned char *)&c->material.body + i, sizeof lane);
        if (!isfinite(lane)) return -1;
    }

    int slotIdx = -1;
    ModernRibbon *r = NULL;
    for (int i = 0; i < TRAIL_RIBBON_GPU_CAPACITY; i++) {
        if (!s_ribbons[i].active && !s_ribbons[i].reserved) {
            slotIdx = i;
            r = &s_ribbons[i];
            break;
        }
    }
    if (!r) return -1;

    TrailRibbonState state;
    Vector3 head = c->headPosition;
    if (c->mode == TRAIL_RIBBON_HEAD_ANCHORED) {
        MotionFrameSnapshot frame;
        if (!MotionFrame_Snapshot(c->attachment, c->attachmentOffset, &frame)) return -1;
        head = frame.position;
    }
    if (!TrailRibbon_Initialize(&state, c->nodeCount, head, c->tailDirection, c->lengthM, c->initialVelocity, c->mode))
        return -1;

    MotionPathTransport transport = c->pathTransport;
    if (transport.field) {
        MotionPathTransportSnapshot view;
        if (c->mode != TRAIL_RIBBON_FREE || !isfinite(transport.speedMps) || transport.speedMps < 0.0f ||
            !isfinite(transport.startDistanceM) || !Field_FiniteVector(transport.laneOffset) ||
            !MotionFields_GetPathTransport(transport.field, &view))
            return -1;
        if (transport.captureBirthLane)
            transport.laneOffset = MotionVec_Add(transport.laneOffset, MotionPathTransport_CaptureLane(&view, head));
        for (int n = 0; n < state.count; n++) {
            state.position[n] = MotionPathTransport_Sample(&view, transport.startDistanceM - n * state.restLength[1],
                transport.respondToField ? (Vector3){0} : transport.laneOffset);
            state.previous[n] = state.position[n];
            state.velocity[n] = (Vector3){0};
        }
    }

    int gpu = -1;
    if (c->backend == TRAIL_RIBBON_GPU_ONLY && c->appearance.enabled &&
        !TrailRibbonGpu_AppearanceAvailable()) return -1;
    if (c->backend == TRAIL_RIBBON_GPU_ONLY || (c->backend == TRAIL_RIBBON_AUTO && !c->appearance.enabled))
        gpu = TrailRibbonGpu_Spawn(&state, &c->material);
    if (c->backend == TRAIL_RIBBON_GPU_ONLY && gpu < 0) return -1;

    TrailConfig legacy = {0};
    legacy.type = TRAIL_TYPE_FOLLOWER;
    legacy.pos = head;
    legacy.life = c->lifetimeSec;
    legacy.thick = c->widthM * 0.5f;
    legacy.tint = c->color;
    legacy.tex = c->texture;
    legacy.trailLength = (float)c->nodeCount;
    legacy.useCustomBlendMode = true;
    legacy.blendMode = BLEND_ALPHA;
    legacy.disableInnerCore = true;

    if (c->appearance.enabled) {
        legacy.material = c->appearance.material;
        legacy.deform = c->appearance.deform;
        legacy.deform.mode = 0.0f;
        legacy.widthEnvelope = c->appearance.widthEnvelope;
        legacy.widthCurve = c->appearance.widthCurve;
        legacy.alphaCurve = c->appearance.alphaCurve;
        legacy.gradient = c->appearance.gradient;
        legacy.ribbonMode = (RibbonMode)c->appearance.ribbonMode;
        legacy.fixedNormal = c->appearance.fixedNormal;
        legacy.blendMode = c->appearance.blendMode;
    }

    // Pool eviction may invoke an onDeath callback that spawns another ribbon.
    r->reserved = true;
    int id = SpawnTrailEntity(legacy);
    r->reserved = false;
    if (id < 0) {
        if (gpu >= 0) TrailRibbonGpu_Kill(gpu);
        return -1;
    }

    memset(r, 0, sizeof(*r));
    r->active = true;
    r->trailId = id;
    r->gpuSlot = gpu;
    r->config = *c;
    r->state = state;
    r->config.pathTransport = transport;
    r->pathDistanceM = transport.startDistanceM;
    s_trailToRibbonSlot[id] = (short)slotIdx;

    TrailEntity *entity = GetTrail(id);
    if (c->appearance.enabled) {
        const TrailRibbonAppearance *a = &r->config.appearance;
        /* Point layers at the persistent copy inside r->config.appearance */
        entity->layers = a->layers;
        entity->layerCount = a->layerCount;
        entity->laidDist = r->config.lengthM;
    }
    CopyRenderHistory(r, entity);

    if (getenv("WUXING_TRAIL_MOTION_TRACE"))
        TraceLog(LOG_INFO, "TRAIL_MOTION: trail=%d backend=%s nodes=%d mode=%s", id,
            gpu >= 0 ? "GPU" : "CPU", state.count,
            state.mode == TRAIL_RIBBON_HEAD_ANCHORED ? "anchored" : "free");
    return id;
}

bool TrailRibbon_ReleaseHead(int id) {
    ModernRibbon *r = FindRibbon(id);
    if (!r || r->config.mode != TRAIL_RIBBON_HEAD_ANCHORED) return false;
    TrailRibbonAnchor anchor = {0};
    SampleAnchor(r, &anchor);
    TrailRibbon_Release(&r->state, &anchor);
    r->config.mode = TRAIL_RIBBON_FREE;
    if (r->gpuSlot >= 0) TrailRibbonGpu_Release(r->gpuSlot, &anchor);
    return true;
}

const TrailRibbonState *TrailRibbon_GetState(int id) {
    ModernRibbon *r = FindRibbon(id);
    return (r && r->gpuSlot < 0) ? &r->state : NULL;
}

TrailRibbonBackend TrailRibbon_GetBackend(int id) {
    ModernRibbon *r = FindRibbon(id);
    return (r && r->gpuSlot >= 0) ? TRAIL_RIBBON_GPU_ONLY : TRAIL_RIBBON_CPU_ONLY;
}

void TrailRibbonSystem_Reset(void) {
    EnsureLookupInitialized();
    for (int i = 0; i < TRAIL_RIBBON_GPU_CAPACITY; i++) {
        if (s_ribbons[i].active && s_ribbons[i].gpuSlot >= 0)
            TrailRibbonGpu_Kill(s_ribbons[i].gpuSlot);
    }
    memset(s_ribbons, 0, sizeof(s_ribbons));
    memset(s_trailToRibbonSlot, -1, sizeof(s_trailToRibbonSlot));
    for (int i = 0; i < TRAIL_ATTACHMENT_CAPACITY; i++) {
        MotionFrame_Destroy(s_ownedAttachments[i]);
        s_ownedAttachments[i] = 0;
    }
}

void TrailRibbonSystem_BeginUpdate(float dt, float time) {
    s_time = time;
    TrailRibbonGpu_BeginUpdate(dt, time);
}

void TrailRibbonSystem_EndUpdate(void) {
    TrailRibbonGpu_EndUpdate();
}

typedef struct {
    ModernRibbon *ribbon;
    BodyPhysicalProperties body;
    Vector3 gravity;
    unsigned int receiverMask;
    float windScale;
    bool windZoneActive;
} RibbonMotionContext;

static void SampleMotion(void *user, Vector3 position, Vector3 velocity, float dt, int node, float offset,
    FieldSample *sample, Vector3 *air) {
    RibbonMotionContext *ctx = (RibbonMotionContext *)user;
    ModernRibbon *r = ctx->ribbon;
    const MotionBodyProfile *profile = &r->config.material.body;
    float evalTime = s_time + offset;
    MediumProperties medium = Wind_EvaluateBackgroundMedium(position, evalTime, ctx->gravity);
    if (profile->airDensityKgM3 > 0.0f) medium.densityKgM3 = profile->airDensityKgM3;
    ReceiverConstraints constraints = {.mode = RECEIVER_FREE, .permittedAxes = {1, 1, 1}};
    MotionFields_SampleSpatialBodyAtOffset(position, velocity, &ctx->body, &medium, &constraints, dt, offset,
        ctx->receiverMask, &r->receivers[node], sample);
    *air = medium.velocityMps;
    if (ctx->windZoneActive) {
        sample->accelerationMps2 = MotionVec_Add(sample->accelerationMps2,
            MotionVec_Scale(WindZone_Evaluate(position, velocity, evalTime), ctx->windScale));
    }
}

static void ResolveGround(TrailRibbonState *s) {
    for (int n = s->mode == TRAIL_RIBBON_HEAD_ANCHORED ? 1 : 0; n < s->count; ++n) {
        float y;
        if (!Wind_SampleTerrain(s->position[n].x, s->position[n].z, &y) ||
            !isfinite(y) || s->position[n].y >= y + 0.02f) continue;
        s->position[n].y = y + 0.02f;
        if (s->velocity[n].y < 0.0f) s->velocity[n].y *= -0.2f;
        s->velocity[n].x *= 0.8f;
        s->velocity[n].z *= 0.8f;
    }
}

bool TrailRibbonSystem_Update(int id, float dt) {
    ModernRibbon *r = FindRibbon(id);
    if (!r) return false;
    if (!isfinite(dt) || dt <= 0.0f) return true;
    if (r->config.pathTransport.field) {
        MotionPathTransportSnapshot view;
        if (MotionFields_GetPathTransport(r->config.pathTransport.field, &view) && isfinite(dt) && dt > 0.0f) {
            r->pathDistanceM = fminf(view.path->length + r->config.lengthM,
                r->pathDistanceM + r->config.pathTransport.speedMps * dt);
            if (r->gpuSlot >= 0) {
                TrailRibbonGpu_SetPathTransport(r->gpuSlot, &r->config.pathTransport, r->pathDistanceM);
            } else {
                BodyPhysicalProperties body = MotionBody_GetPhysicalProperties(&r->config.material.body);
                Vector3 gravity = {0.0f, -9.81f * r->config.material.body.gravityScale, 0.0f};
                float invDt = 1.0f / dt;
                float invSpeed = (r->config.pathTransport.speedMps > 1e-5f)
                                     ? (1.0f / r->config.pathTransport.speedMps) : 0.0f;
                for (int n = 0; n < r->state.count; n++) {
                    Vector3 old = r->state.position[n];
                    r->state.previous[n] = old;
                    float nodeOffsetM = (float)n * r->state.restLength[1];
                    float distance = r->pathDistanceM - nodeOffsetM;
                    if (r->config.pathTransport.respondToField) {
                        float lag = nodeOffsetM * invSpeed;
                        r->state.position[n] = MotionPathTransport_Advance(&view, distance,
                            r->config.pathTransport.laneOffset, lag, dt, &body,
                            r->config.material.body.airDensityKgM3, gravity, &r->pathState[n]);
                    } else {
                        r->state.position[n] = MotionPathTransport_Sample(&view,
                            distance, r->config.pathTransport.laneOffset);
                    }
                    r->state.velocity[n] = MotionVec_Scale(MotionVec_Sub(r->state.position[n], old), invDt);
                }
                CopyRenderHistory(r, GetTrail(id));
            }
        }
        return true;
    }

    TrailRibbonAnchor anchor = {0};
    if (r->config.mode == TRAIL_RIBBON_HEAD_ANCHORED && !SampleAnchor(r, &anchor)) {
        TrailRibbon_Release(&r->state, NULL);
        r->config.mode = TRAIL_RIBBON_FREE;
    }
    if (r->gpuSlot >= 0) {
        TrailRibbonGpu_Update(r->gpuSlot, dt, &anchor);
    } else {
        const MotionBodyProfile *profile = &r->config.material.body;
        RibbonMotionContext ctx = {
            .ribbon = r,
            .body = MotionBody_GetPhysicalProperties(profile),
            .gravity = {0.0f, -9.81f * profile->gravityScale, 0.0f},
            .receiverMask = r->config.material.receiverMask ? r->config.material.receiverMask : MOTION_RECEIVER_TRAIL,
            .windScale = profile->windAccelerationScale * profile->windSusceptibility,
            .windZoneActive = WindZone_IsActive()
        };
        int steps = TrailRibbon_AdvanceContacts(&r->state, &r->config.material, dt,
                                                &anchor, SampleMotion, &ctx, ResolveGround);
        if (steps || anchor.discontinuity) {
            TrailEntity *entity = GetTrail(id);
            if (anchor.discontinuity && entity) entity->position = r->state.position[0];
            CopyRenderHistory(r, entity);
        }
    }
    return true;
}

void TrailRibbonSystem_Kill(int id) {
    ModernRibbon *r = FindRibbon(id);
    if (!r) return;
    if (r->gpuSlot >= 0) TrailRibbonGpu_Kill(r->gpuSlot);
    r->active = false;
    if (id >= 0 && id < MAX_TRAIL_PARTICLES)
        s_trailToRibbonSlot[id] = -1;
}

bool TrailRibbonSystem_IsModern(int id) {
    return FindRibbon(id) != NULL;
}

static inline bool IsCpuRibbonVisible(const ModernRibbon *r, Camera3D camera) {
    int count = r->state.count;
    if (count < 2) return false;
    Vector3 head = r->state.position[0];
    Vector3 tail = r->state.position[count - 1];
    Vector3 center = Vector3Scale(Vector3Add(head, tail), 0.5f);
    float radius = fmaxf(Vector3Distance(head, tail) * 0.5f, r->config.lengthM) + r->config.widthM + 2.0f;
    Vector3 camToCenter = Vector3Subtract(center, camera.position);
    float maxDist = 500.0f + radius;
    if (Vector3LengthSqr(camToCenter) > maxDist * maxDist) return false;
    Vector3 camFwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    if (Vector3DotProduct(camToCenter, camFwd) < -radius) return false;
    return true;
}

static void DrawAppearance(ModernRibbon *r, TrailEntity *t, Camera3D camera, int filter) {
    bool emits = (t->blendMode != BLEND_ALPHA);
    bool hasAlphaBody = (!emits) || (t->material.bodyOpacity > 0.0f);
    if (filter == 0 && !hasAlphaBody) return;
    if (filter == 1 && !emits) return;
    if (r->gpuSlot < 0 && !IsCpuRibbonVisible(r, camera)) return;

    if (!s_cpuAppearanceShader.id && r->gpuSlot < 0) {
        s_cpuAppearanceShader = ResourceManager_LoadShader(
            "core/trails/shaders/trail_deform.vs", "core/trails/shaders/trail_deform.fs");
    }
    int count = r->state.count;
    int layers = (t->layerCount > 0) ? t->layerCount : 1;
    float life = fminf(1.0f, t->lifetime / t->maxLifetime);
    VFXContrastLayer contrastLayer = (filter == 0 || !emits) ? VFX_CONTRAST_BODY : VFX_CONTRAST_EMISSION;

    Color baseColors[TRAIL_RIBBON_MAX_NODES];
    float opacity[TRAIL_RIBBON_MAX_NODES], widths[TRAIL_RIBBON_MAX_NODES];
    float invCountMinus1 = 1.0f / (float)(count - 1);
    for (int n = 0; n < count; ++n) {
        float head = (float)(count - 1 - n) * invCountMinus1;
        baseColors[n] = t->gradient ? ColorGradient_Sample(t->gradient, head) : r->config.color;
        opacity[n] = life * (t->alphaCurve ? fminf(1.0f, fmaxf(0.0f, SkillCurve_Eval(t->alphaCurve, head))) : 1.0f);
        widths[n] = TrailRibbon_WidthEnvelope(t, head, s_time);
    }
    for (int layer = 0; layer < layers; layer++) {
        if (filter == 0 && emits && layers >= 2 && layer != 1) continue;
        TrailLayer fallback = {0};
        const TrailLayer *ly = t->layerCount ? &t->layers[layer] : &fallback;
        float widthMul = (ly->widthMul > 0.0f) ? ly->widthMul : 1.0f;
        float alpha = filter == 0 && emits ? 1.0f : TrailRibbon_LayerAlpha(t, ly, filter);
        bool whiten = !(filter == 0 && emits && t->material.bodyOpacity > 0.0f);
        float whitenFactor = (whiten && ly->whiten > 0.0f) ? fminf(ly->whiten, 1.0f) : 0.0f;

        Vector4 colors[TRAIL_RIBBON_MAX_NODES];
        RibbonPoint points[TRAIL_RIBBON_MAX_NODES];

        for (int n = 0; n < count; n++) {
            float segNorm = (float)n * invCountMinus1;
            float head = (float)(count - 1 - n) * invCountMinus1;
            Color c = baseColors[n];
            if (whitenFactor > 0.0f) {
                c.r = (unsigned char)(c.r + (255 - c.r) * whitenFactor + 0.5f);
                c.g = (unsigned char)(c.g + (255 - c.g) * whitenFactor + 0.5f);
                c.b = (unsigned char)(c.b + (255 - c.b) * whitenFactor + 0.5f);
            }
            float a = alpha * opacity[n];
            if (ly->headAlphaPow > 0.0f) a *= powf(head, ly->headAlphaPow);
            c.a = (unsigned char)fminf(255.0f, fmaxf(0.0f, (float)c.a * a + 0.5f));
            float wEnv = widths[n];

            if (r->gpuSlot >= 0) {
                Color gpuColor = VFXContrast_ApplyColor(c, t->material.contrastProfile, contrastLayer);
                colors[n] = (Vector4){gpuColor.r / 255.0f, gpuColor.g / 255.0f, gpuColor.b / 255.0f, gpuColor.a / 255.0f};
            } else {
                points[n] = (RibbonPoint){
                    .position = r->state.position[n],
                    .halfWidth = r->config.widthM * 0.5f * widthMul * wEnv,
                    .v = segNorm,
                    .tint = c
                };
            }
        }

        Texture2D fallbackTex = t->sprite.id ? t->sprite : TrailSystem_GetGlobalTexture();
        Texture2D tex = ly->texture && ly->texture->id ? *ly->texture : (r->config.texture.id ? r->config.texture : fallbackTex);
        if (r->gpuSlot >= 0) {
            TrailRibbonGpu_DrawAppearance(r->gpuSlot, camera, r->config.widthM * widthMul, tex, t, filter, colors, widths);
        } else {
            rlDrawRenderBatchActive();
            BeginBlendMode(filter == 0 ? BLEND_ALPHA : t->blendMode);
            BeginShaderMode(s_cpuAppearanceShader);
            TrailRibbon_BindAppearance(s_cpuAppearanceShader, t, camera, filter);
            rlDisableDepthMask();
            DrawRibbonStripDeformedProfiledEx(points, count, tex, camera, t->ribbonMode, t->fixedNormal,
                t->material.contrastProfile, contrastLayer);
            rlDrawRenderBatchActive();
            rlEnableDepthMask();
            EndShaderMode();
            EndBlendMode();
        }
    }
}

void TrailRibbonSystem_Draw(Camera3D camera, int layerFilter) {
    for (int i = 0; i < TRAIL_RIBBON_GPU_CAPACITY; i++) {
        ModernRibbon *r = &s_ribbons[i];
        if (!r->active) continue;
        TrailEntity *t = GetTrail(r->trailId);
        if (!t || !t->active) continue;
        if (r->config.appearance.enabled) {
            DrawAppearance(r, t, camera, layerFilter);
            continue;
        }
        if (layerFilter == 1) continue;
        Color color = r->config.color;
        color.a = (unsigned char)((float)color.a * fminf(1.0f, t->lifetime / t->maxLifetime));
        if (color.a == 0) continue;
        if (r->gpuSlot >= 0) {
            TrailRibbonGpu_Draw(r->gpuSlot, camera, r->config.widthM, color, r->config.texture);
            continue;
        }
        if (!IsCpuRibbonVisible(r, camera)) continue;
        if (!s_cpuShader.id) s_cpuShader = ResourceManager_LoadShader(NULL, "core/trails/shaders/trail_ribbon_gpu.fs");
        RibbonPoint points[TRAIL_RIBBON_MAX_NODES];
        float halfW = r->config.widthM * 0.5f;
        float arc = r->renderArc[r->state.count - 1];
        float invArc = arc > 1e-6f ? 1.0f / arc : 0.0f;
        for (int n = 0; n < r->state.count; n++) {
            points[n] = (RibbonPoint){
                .position = r->state.position[n],
                .halfWidth = halfW,
                .v = r->renderArc[n] * invArc,
                .tint = color
            };
        }
        rlDrawRenderBatchActive();
        BeginBlendMode(BLEND_ALPHA);
        BeginShaderMode(s_cpuShader);
        rlDisableDepthMask();
        DrawRibbonStrip(points, r->state.count, r->config.texture, camera);
        rlDrawRenderBatchActive();
        rlEnableDepthMask();
        EndShaderMode();
        EndBlendMode();
    }
}

void TrailRibbonSystem_Unload(void) {
    TrailRibbonSystem_Reset();
    TrailRibbonGpu_Unload();
    s_cpuShader = (Shader){0};
    s_cpuAppearanceShader = (Shader){0};
}
