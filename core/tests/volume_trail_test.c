// Runs the composition against a deterministic TrailSystem stand-in.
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
static inline Vector3 Vector3Reject(Vector3 a, Vector3 axis)
{
    return Vector3Subtract(a, Vector3Scale(axis, Vector3DotProduct(a, axis)));
}
#include "core/trails/trail_system.h"
#include "core/composition/visual_composer.h"
#include "core/vfx_surface_registry.h"
#include <stdio.h>

#define MOCK_TRAILS 64
static TrailEntity s_mockTrails[MOCK_TRAILS];

#define LOG_WARNING 4
#define TraceLog(level, ...) ((void)(level))

bool Tuning_RegisterFloat(const char *key, float *value, float defaultValue)
{
    (void)key;
    *value = defaultValue;
    return true;
}

static VC_MaterialId s_mockLastMaterial;
const VFX_ElementMaterial *VFX_Material(VC_MaterialId id)
{
    s_mockLastMaterial = id;
    static const VFX_ElementMaterial material = {
        .body = {80, 100, 125, 255}, .glow = {130, 155, 230, 255},
    };
    return &material;
}

const VFX_SurfaceProfile *VFX_SurfaceRegistry_Get(VFX_SurfaceId id)
{
    static VFX_SurfaceProfile profile;
    profile.body.id = (unsigned)id + 1;
    return &profile;
}

void MeshDeform_Clear(MeshDeformField *field)
{
    *field = (MeshDeformField){0};
}

bool MeshDeform_AddLayer(MeshDeformField *field, MeshDeformLayer layer)
{
    if (field->layerCount >= MESH_DEFORM_MAX_LAYERS) return false;
    field->layers[field->layerCount++] = layer;
    return true;
}

int SpawnTrailEntity(TrailConfig config)
{
    for (int i = 0; i < MOCK_TRAILS; i++)
    {
        if (s_mockTrails[i].active) continue;
        s_mockTrails[i] = (TrailEntity){
            .active = true, .ownerTag = config.ownerTag, .type = config.type,
            .tubeVolumeShading = config.tubeVolumeShading, .shape = config.shape,
            .tubeShapeConfig = config.tubeShapeConfig, .thickness = config.thick,
            .layers = config.layers, .layerCount = config.layerCount, .position = config.pos,
            .sampleHz = config.sampleHz, .trailLength = config.trailLength,
            .idleSpeed = config.idleSpeed, .teleportSpeed = config.teleportSpeed,
            .minVertexDistance = config.minVertexDistance,
        };
        return i;
    }
    return -1;
}

TrailEntity *GetTrail(int id)
{
    return id >= 0 && id < MOCK_TRAILS ? &s_mockTrails[id] : NULL;
}

void KillTrail(int id)
{
    s_mockTrails[id].active = false;
}

void Trail_SetStaticPath(int id, Vector3 tail, Vector3 head, int count)
{
    TrailEntity *entity = GetTrail(id);
    if (entity->type != TRAIL_TYPE_FOLLOWER) return;
    entity->frozen = true;
    entity->historyCount = count;
    entity->historyHead = count - 1;
    Vector3 span = Vector3Subtract(head, tail);
    for (int i = 0; i < count; i++)
        entity->history[i] = Vector3Add(tail, Vector3Scale(span, (float)i / (count - 1)));
}

void Trail_AttachToTransform(int id, const Matrix *transform, Vector3 offset)
{
    (void)offset;
    GetTrail(id)->attachedTransform = transform;
}

static Vector3 Vector3Lerp(Vector3 a, Vector3 b, float u)
{
    return Vector3Add(a, Vector3Scale(Vector3Subtract(b, a), u));
}

static Vector3 Vector3Negate(Vector3 a) { return Vector3Scale(a, -1.0f); }
static float Vector3Length(Vector3 a) { return sqrtf(Vector3LengthSqr(a)); }
static Vector3 Vector3RotateByAxisAngle(Vector3 v, Vector3 axis, float angle)
{
    float c = cosf(angle), s = sinf(angle);
    return Vector3Add(Vector3Scale(v, c), Vector3Add(Vector3Scale(Vector3CrossProduct(axis, v), s),
                      Vector3Scale(axis, Vector3DotProduct(axis, v) * (1.0f - c))));
}

void UpdateFollowerPosition(int id, Vector3 pos)
{
    TrailEntity *t = GetTrail(id);
    if (t->historyCount)
        t->historyHead = (t->historyHead + 1) % TRAIL_HISTORY_COUNT;
    if (t->historyCount < (int)t->trailLength) t->historyCount++;
    t->history[t->historyHead] = t->nodeHome[t->historyHead] = pos;
    t->position = pos;
}

static void FollowerCut(TrailEntity *t, Vector3 tip)
{
    t->historyHead = 0;
    t->historyCount = 1;
    t->history[0] = t->nodeHome[0] = tip;
}

#include "core/trails/trail_volume_wake.inl"

MeshDeformField MeshDeform_CreatePreset(MeshDeformPreset preset)
{
    (void)preset;
    return (MeshDeformField){0};
}

static int s_deformSampleCount;
MeshDeformResult MeshDeform_Evaluate(const MeshDeformField *f, Vector2 surf, Vector2 material,
                                     float time, Vector3 normal, Vector3 tangent, Vector3 axis)
{
    (void)f; (void)surf; (void)material; (void)time; (void)normal; (void)tangent; (void)axis;
    s_deformSampleCount++;
    return (MeshDeformResult){0};
}

Vector3 PMSweptSection_ClampOffset(Vector3 offset, float radius, float frac, float limit)
{
    (void)radius; (void)frac; (void)limit;
    return offset;
}

// The mesh builder is real. This test has no graphics submission.
#define RL_QUADS 7
#define rlPushMatrix() ((void)0)
#define rlPopMatrix() ((void)0)
#define rlBegin(mode) ((void)(mode))
#define rlEnd() ((void)0)
#define rlCheckRenderBatchLimit(n) ((void)(n))
#define rlColor4ub(r,g,b,a) ((void)(r), (void)(g), (void)(b), (void)(a))
#define rlNormal3f(x,y,z) ((void)(x), (void)(y), (void)(z))
#define rlTexCoord2f(x,y) ((void)(x), (void)(y))
#define rlVertex3f(x,y,z) ((void)(x), (void)(y), (void)(z))
#include "core/geometry/pm_tube.inl"

#include "core/composition/common/vc_volume_trail.inl"

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; } \
} while (0)

static Vector3 WakeAtFps(int fps)
{
    const int id = MOCK_TRAILS - 1;
    Matrix transform = {.m0 = 1, .m5 = 1, .m10 = 1, .m15 = 1};
    TrailVolumeWake wake = {.memory = 0.93f, .lift = 1.3f};
    TrailEntity *entity = GetTrail(id);
    *entity = (TrailEntity){
        .active = true, .attachedTransform = &transform, .volumeWake = &wake,
        .hasPrevAttach = true, .sampleHz = 60.0f, .trailLength = TRAIL_HISTORY_COUNT,
        .idleSpeed = 0.1f, .teleportSpeed = 45.0f,
    };
    for (int frame = 1; frame <= fps; frame++)
    {
        transform.m12 = 4.0f * (float)frame / (float)fps;
        TrailVolume_UpdateWake(id, entity, 1.0f / fps);
    }
    int tail = (entity->historyHead + 1 - entity->historyCount + TRAIL_HISTORY_COUNT) % TRAIL_HISTORY_COUNT;
    Vector3 result = entity->history[tail];
    *entity = (TrailEntity){0};
    return result;
}

static int TestTubeGeometry(void)
{
    const Vector3 repeated[] = {{0, 0, 0}, {0, 0, 0}, {0, 2, 0}, {0, 2, 0}};
    const Vector3 kink[] = {{0, 0, 0}, {0.7f, 0, 0}, {0.7f, 0, 0.14f}, {0.0f, 0, 0.14f}};
    PMTubeMesh mesh;
    PMTubeConfig tube = PMTube_DefaultConfig();
    tube.sectionAspect = 0.5f;
    PMTube_BuildAlongPath(&mesh, repeated, 4, 1.0f, 0.0f, 1.0f, 0.0f, 12, 16, &tube);
    CHECK(mesh.segments == 12 && mesh.radialSegs == 16);
    CHECK(Vector3Distance(mesh.rings[0][0], mesh.tailCenter) > 0.95f);
    CHECK(fabsf(Vector3Distance(mesh.rings[0][4], mesh.tailCenter) - 0.5f) < 1e-4f);
    CHECK(Vector3Distance(mesh.tailCenter, repeated[0]) < 1e-4f &&
          Vector3Distance(mesh.headCenter, repeated[3]) < 1e-4f);
    PMTube_BuildAlongPath(&mesh, repeated, 4, 1.0f, 1.0f, 0.0f, 0.0f, 12, 16, &tube);
    CHECK(mesh.tailTangent.y < -0.99f && mesh.headTangent.y < -0.99f);
    PMTube_BuildAlongPath(&mesh, repeated, 2, 1.0f, 0.0f, 1.0f, 0.0f, 12, 16, &tube);
    CHECK(mesh.segments == 0);
    MeshDeformField noise = {0};
    tube.noiseField = &noise;
    s_deformSampleCount = 0;
    tube.noiseAmp = 0.0f;
    PMTube_BuildAlongPath(&mesh, repeated, 4, 1.0f, 0.0f, 1.0f, 0.0f, 12, 16, &tube);
    CHECK(s_deformSampleCount == 0);
    tube.noiseAmp = 0.3f;
    PMTube_BuildAlongPath(&mesh, kink, 4, 1.0f, 0.0f, 1.0f, 0.0f, 24, 16, &tube);
    CHECK(mesh.segments == 24 && s_deformSampleCount > 0);
    for (int i = 0; i <= mesh.segments; i++)
        for (int j = 0; j < mesh.radialSegs; j++)
        {
            CHECK(VolumeTrail_FiniteVector(mesh.rings[i][j]));
            CHECK(fabsf(Vector3LengthSqr(mesh.normals[i][j]) - 1.0f) < 1e-4f);
        }
    float crossSection = Vector3Distance(mesh.rings[12][0], mesh.rings[12][8]);
    CHECK(crossSection < 1.2f);
    return 0;
}

int main(void)
{
    const Vector3 origin = {1, 2, 3};
    const Vector3 axis = {1, 0, 0};
    Matrix transform = {.m0 = 1, .m5 = 1, .m10 = 1, .m15 = 1, .m12 = 7};
    int plume = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_SMOKE_PLUME, origin, axis, NULL, 1);
    int wake = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_SOOT_WAKE, origin, axis, &transform, 1);
    CHECK(plume > 0 && wake > 0 && plume != wake);
    CHECK(VFX_VolumeTrail_IsActive(plume) && VFX_VolumeTrail_IsActive(wake));
    TrailEntity *fixed = VolumeTrail_GetEntity(VolumeTrail_Find(plume));
    TrailEntity *moving = VolumeTrail_GetEntity(VolumeTrail_Find(wake));
    CHECK(fixed && moving && fixed != moving);
    CHECK(fixed->tubeVolumeShading && moving->tubeVolumeShading);
    CHECK(fixed->shape == TRAIL_SHAPE_TUBE && moving->shape == TRAIL_SHAPE_TUBE);
    CHECK(!fixed->tubeShapeConfig->anchorAtTail && moving->tubeShapeConfig->anchorAtTail);
    CHECK(fixed->attachedTransform == NULL && fixed->frozen && fixed->historyCount > 1);
    CHECK(moving->attachedTransform == &transform && moving->position.x == 7);

    int tip = fixed->historyHead;
    Vector3 before = fixed->history[tip];
    VC_VolumeTrail_Update(0.2f);
    CHECK(Vector3Distance(fixed->history[0], origin) == 0.0f);
    CHECK(fabsf(fixed->history[tip].x - before.x) < 1e-5f);
    CHECK(Vector3Distance(fixed->history[tip], before) > 0.01f);
    CHECK(fixed->nodeUV[tip] > k_volumeTrailPresets[VFX_VOLUME_TRAIL_SMOKE_PLUME].span);
    CHECK(fixed->layerCount == 1 && moving->layerCount == 1);

    Vector3 thirty = WakeAtFps(30);
    Vector3 sixty = WakeAtFps(60);
    Vector3 fast = WakeAtFps(144);
    CHECK(thirty.y > 0.30f && Vector3Distance(thirty, sixty) < 1e-4f &&
          Vector3Distance(sixty, fast) < 1e-4f);
    CHECK(TestTubeGeometry() == 0);

    // The live head stays at the emitted point while older smoke rises.
    int movingId = (int)(moving - s_mockTrails);
    for (int frame = 1; frame <= 3; frame++)
    {
        transform.m12 = 7.0f + frame * 0.055f;
        TrailVolume_UpdateWake(movingId, moving, 1.0f / 60.0f);
    }
    CHECK(moving->historyCount == 4);
    CHECK(moving->history[moving->historyHead].y == 0.0f && moving->history[0].y > 0.0f);

    int incense = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_INCENSE_THREAD, origin, axis, NULL, 1);
    CHECK(incense > 0);
    VC_VolumeTrail_Update(0.5f);
    VC_VolumeTrail *changing = VolumeTrail_Find(incense);
    double flowBefore = changing->flowDistance;
    VFX_VolumeTrailConfig changed = changing->profile;
    changed.rise = 2.0f;
    CHECK(VFX_VolumeTrail_UpdateConfig(incense, &changed));
    CHECK(changing->flowDistance == flowBefore);
    VC_VolumeTrail_Update(0.125f);
    CHECK(fabs(changing->flowDistance - flowBefore - 0.25) < 1e-7);
    VFX_KillVolumeTrail(incense);

    VFX_VolumeTrailConfig edit;
    VFX_VolumeTrail_ApplyPreset(&edit, VFX_VOLUME_TRAIL_SOOT_WAKE);
    VFX_ParamDef params[48];
    int count = VFX_VolumeTrail_GetParams(&edit, params, 48);
    CHECK(count >= 24 && count < 48);
    CHECK(params[0].valPtr == &edit.preset && params[0].enumCount == VFX_VOLUME_TRAIL_PRESET_COUNT);
    VFX_ParamDef *radius = NULL;
    for (int i = 0; i < count; i++)
        if (params[i].valPtr == &edit.radius) radius = &params[i];
    CHECK(radius && VFX_VolumeTrail_GetParams(&edit, params, 1) == 1);
    VFX_Param_SetNormalized(radius, 0.5f);
    edit.opacity = 1.70f;
    edit.span = 0.20f;
    edit.aspect = 0.48f;
    edit.puffs = 0.6f;
    edit.puffRate = 1.1f;
    int head = moving->historyHead;
    double phase = VolumeTrail_Find(wake)->elapsed;
    CHECK(VFX_VolumeTrail_UpdateConfig(wake, &edit));
    CHECK(moving->historyHead == head && moving->historyCount == 4);
    CHECK(moving->tubeMaxRings == 13 && moving->trailLength == 13);
    CHECK(VolumeTrail_Find(wake)->elapsed == phase && moving->attachedTransform == &transform);
    CHECK(moving->thickness == edit.radius && moving->volumeOptics->density == edit.opacity);
    CHECK(moving->tubeShapeConfig->sectionAspect == edit.aspect);
    CHECK(moving->tubeShapeConfig->puffAmplitude == edit.puffs);
    edit.radius = NAN;
    CHECK(!VFX_VolumeTrail_UpdateConfig(wake, &edit));
    VFX_VolumeTrail_ApplyPreset(&edit, VFX_VOLUME_TRAIL_JADE_VORTEX);
    CHECK(!VFX_VolumeTrail_UpdateConfig(wake, &edit));
    VFX_VolumeTrail_ApplyPreset(&edit, VFX_VOLUME_TRAIL_THUNDER_WAKE);
    edit.emission = 0.0f;
    CHECK(VFX_VolumeTrail_UpdateConfig(wake, &edit));
    CHECK(moving->blendMode == BLEND_ALPHA_PREMULTIPLY && moving->volumeOptics->emission == 0.0f);
    VFX_VolumeTrail_ApplyPreset(&edit, VFX_VOLUME_TRAIL_SOOT_WAKE);
    CHECK(VFX_VolumeTrail_UpdateConfig(wake, &edit));

    transform.m12 = 25.0f;
    TrailVolume_UpdateWake(movingId, moving, 1.0f / 60.0f);
    CHECK(moving->historyCount == 1 && moving->history[0].x == 25.0f);
    transform.m12 = 25.3f;
    TrailVolume_UpdateWake(movingId, moving, 1.0f / 15.0f);
    CHECK(moving->historyCount > 1);
    VFX_VolumeTrail_Stop(wake);
    CHECK(moving->active && moving->attachedTransform == NULL && moving->frozen);
    TrailVolume_UpdateWake(movingId, moving, 0.10f);
    CHECK(moving->history[moving->historyHead].y > 0.0f);
    float alpha = moving->layers[0].alphaMul;
    VC_VolumeTrail_Update(0.2f);
    CHECK(moving->active && moving->layers[0].alphaMul < alpha);
    float left = VolumeTrail_Find(wake)->fadeLeft;
    VFX_VolumeTrail_Stop(wake);
    CHECK(VolumeTrail_Find(wake)->fadeLeft == left);
    VC_VolumeTrail_Update(1.0f);
    CHECK(!moving->active);

    int frost = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_FROST_WAKE, origin, axis, &transform, 1);
    CHECK(frost > 0 && frost != wake);
    VFX_KillVolumeTrail(wake);
    CHECK(moving->active && moving->attachedTransform == &transform);
    moving->ownerTag = 49; // TrailSystem slot was reused by an unrelated producer.
    CHECK(!VFX_VolumeTrail_IsActive(frost));
    VFX_KillVolumeTrail(frost);
    CHECK(moving->active && moving->ownerTag == 49);
    KillTrail((int)(moving - s_mockTrails));

    for (int i = 0; i < VFX_VOLUME_TRAIL_PRESET_COUNT; i++)
    {
        VFX_VolumeTrailPreset preset = (VFX_VolumeTrailPreset)i;
        int handle = VFX_VolumeTrail_Spawn(preset, origin, (Vector3){0}, &transform, 2);
        CHECK(handle > 0);
        VC_VolumeTrail *trail = VolumeTrail_Find(handle);
        TrailEntity *entity = VolumeTrail_GetEntity(trail);
        CHECK(entity && entity->thickness == 2.0f * k_volumeTrailPresets[preset].radius);
        bool emits = VolumeTrail_ProfileEmits(&trail->profile, trail->profile.kind);
        CHECK(entity->blendMode == (emits ? BLEND_ALPHA_PREMULTIPLY : BLEND_ALPHA));
        if (preset == VFX_VOLUME_TRAIL_VENOM_WAKE)
            CHECK(emits && entity->volumeOptics->emission > 0.5f && entity->volumeOptics->rimHalo > 1.0f);
        if (preset == VFX_VOLUME_TRAIL_DRAGON_BREATH || preset == VFX_VOLUME_TRAIL_FIRE_TORNADO ||
            preset == VFX_VOLUME_TRAIL_WATER_TORRENT || preset == VFX_VOLUME_TRAIL_SWORD_QI_WAKE)
            CHECK(entity->layerCount == 2);
        if (preset == VFX_VOLUME_TRAIL_FIRE_TORNADO || preset == VFX_VOLUME_TRAIL_SAND_DEVIL)
            CHECK(entity->volumeOptics->twistSpeed > 1.0f && entity->tubeShapeConfig->sectionFlutes >= 3);
        if (preset == VFX_VOLUME_TRAIL_SWORD_QI_WAKE)
            CHECK(entity->tubeShapeConfig->sectionAspect < 0.20f && entity->tubeShapeConfig->crescentArch > 0.2f);
        VFX_KillVolumeTrail(handle);
        CHECK(!entity->active);
    }
    // Dynamic aiming for fixed plumes (Dragon Breath), 3D drift, long >1s wake, emission scale, and seed desync
    int breath = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_DRAGON_BREATH, origin, (Vector3){1, 0, 0}, NULL, 1);
    int breath2 = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_DRAGON_BREATH, origin, (Vector3){1, 0, 0}, NULL, 1);
    CHECK(breath > 0 && breath2 > 0);
    CHECK(VolumeTrail_Find(breath)->seedPhase != VolumeTrail_Find(breath2)->seedPhase);
    VFX_VolumeTrail_SetOriginAxis(breath, (Vector3){4, 2, 1}, (Vector3){0, 0, 1});
    CHECK(fabsf(VolumeTrail_Find(breath)->axis.z - 1.0f) < 1e-5f && VolumeTrail_Find(breath)->origin.x == 4.0f);
    VFX_VolumeTrail_SetEmissionScale(breath, 0.5f);
    CHECK(fabsf(VolumeTrail_GetEntity(VolumeTrail_Find(breath))->volumeOptics->emission -
                0.5f * k_volumeTrailPresets[VFX_VOLUME_TRAIL_DRAGON_BREATH].emission) < 1e-4f);
    VFX_KillVolumeTrail(breath);
    VFX_KillVolumeTrail(breath2);

    VFX_VolumeTrailConfig longWake;
    VFX_VolumeTrail_ApplyPreset(&longWake, VFX_VOLUME_TRAIL_TAIJI_YIN_YANG);
    longWake.span = 2.4f;
    int lw = VFX_VolumeTrail_SpawnEx(&longWake, origin, axis, &transform);
    CHECK(lw > 0);
    TrailEntity *lwEnt = VolumeTrail_GetEntity(VolumeTrail_Find(lw));
    CHECK(lwEnt->volumeWake->memory > 2.3f && lwEnt->sampleHz < 30.0f && lwEnt->sampleHz >= 20.0f);
    VFX_VolumeTrail_SetDrift(lw, (Vector3){1.5f, -0.4f, -0.8f});
    CHECK(lwEnt->volumeWake->hasCustomDrift && fabsf(lwEnt->volumeWake->drift.x - 1.5f) < 1e-5f);
    VFX_KillVolumeTrail(lw);

    // Comet profile tapers cleanly toward the tail
    PMTubeMesh cometMesh;
    PMTubeConfig cometCfg = PMTube_DefaultConfig();
    cometCfg.anchorAtTail = true;
    cometCfg.radiusTailFrac = 0.65f;
    cometCfg.radiusPow = 1.5f;
    cometCfg.radiusPeakT = 0.14f;
    cometCfg.radiusEndFrac = 0.02f;
    cometCfg.pinchEnd = true;
    const Vector3 straightPath[] = {{0, 0, 0}, {0, 0, 2}, {0, 0, 4}};
    PMTube_BuildAlongPath(&cometMesh, straightPath, 3, 1.0f, 0.0f, 1.0f, 0.0f, 20, 12, &cometCfg);
    CHECK(cometMesh.segments == 20);
    CHECK(cometMesh.ringRadius[0] < 0.10f && cometMesh.ringRadius[17] > 0.85f);

    // Verify expanded 48-slot pool capacity (> 14)
    int poolHandles[20];
    for (int i = 0; i < 20; i++)
    {
        poolHandles[i] = VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_SMOKE_PLUME, origin, axis, NULL, 1);
        CHECK(poolHandles[i] > 0);
    }
    for (int i = 0; i < 20; i++) VFX_KillVolumeTrail(poolHandles[i]);
    CHECK(VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_PRESET_COUNT, origin, axis, &transform, 1) == -1);
    CHECK(VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_FROST_WAKE, origin, axis, NULL, 1) == -1);
    CHECK(VFX_VolumeTrail_Spawn(VFX_VOLUME_TRAIL_SMOKE_PLUME, origin, axis, NULL, NAN) == -1);

    VFX_VolumeTrail_ApplyPreset(&edit, VFX_VOLUME_TRAIL_DUST_SKID);
    transform.m12 = 7.0f;
    int idle = VFX_VolumeTrail_SpawnEx(&edit, origin, axis, &transform);
    CHECK(idle > 0);
    TrailEntity *idleEntity = VolumeTrail_GetEntity(VolumeTrail_Find(idle));
    int idleId = (int)(idleEntity - s_mockTrails);
    transform.m12 += 0.2f;
    TrailVolume_UpdateWake(idleId, idleEntity, 0.10f);
    CHECK(idleEntity->historyCount > 1);
    TrailVolume_UpdateWake(idleId, idleEntity, 1.0f);
    CHECK(idleEntity->historyCount == 0 && idleEntity->active);
    transform.m12 = NAN;
    TrailVolume_UpdateWake(idleId, idleEntity, 0.05f);
    CHECK(!idleEntity->hasPrevAttach);
    transform.m12 = 7.0f;
    TrailVolume_UpdateWake(idleId, idleEntity, 0.05f);
    CHECK(idleEntity->historyCount == 1 && idleEntity->history[0].x == 7.0f);
    VFX_KillVolumeTrail(idle);

    int legacyColumn = VFX_ComposeSmokeColumn(origin, VC_MAT_FIRE, 0.4f, 3.0f, VFX_COLUMN_SMOKE, true);
    int legacyWake = VFX_ComposeVolumeTrail(&transform, VC_MAT_FIRE, 0.2f, 0.5f, VOL_ENERGY, true);
    CHECK(legacyColumn > 0 && legacyWake > 0);
    CHECK(VolumeTrail_GetEntity(VolumeTrail_Find(legacyColumn))->frozen);
    CHECK(VolumeTrail_GetEntity(VolumeTrail_Find(legacyWake))->attachedTransform == &transform);
    VFX_SmokeColumn_Stop(legacyColumn);
    VFX_VolumeTrail_Stop(legacyWake);
    VC_VolumeTrail_Update(1.0f);
    CHECK(!VolumeTrail_Find(legacyColumn) && !VolumeTrail_Find(legacyWake));
    VFX_KillVolumeTrail(plume);
    VC_VolumeTrail_Draw3D((Camera3D){0});
    puts("PASS: presets, fixed motion, wake history, safe stop, stale handles, and legacy wrappers");
    return 0;
}
