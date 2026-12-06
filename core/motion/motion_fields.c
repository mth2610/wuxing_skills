#include "core/motion/motion_fields.h"
#include "core/motion/motion_gpu.h"
#include "core/wind/wind_system.h"
#include <stdlib.h>
#include <float.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

typedef struct
{
  Vector3 boundsMin;
  unsigned int receiverMask;
  Vector3 boundsMax;
  int runtimeIndex;
} MotionBroadphaseEntry;

typedef struct
{
  MotionGuideDesc desc;
  MotionFieldHandle handle;
  float age, distance;
  float cachedEnvelope;
  float invPathLength;
  float headRadius;
  float endRadius;
  MotionPathSample headSample;
  MotionPathSample endSample;
  Vector3 orbitAxisNorm;
  bool fired;
  bool hasFlow;
  int physicalDragLawCount;
  bool physicalHasNonDrag;
  bool physicalHasPathLane;
  Vector3 guideBoundsMin, guideBoundsMax;
} MotionGuideRuntime;

typedef struct { Vector3 position, velocity; float age; bool breakBefore; } MotionWakePoint;
typedef enum { MOTION_EXT_NONE, MOTION_EXT_TOROIDAL, MOTION_EXT_DIRECTIONAL, MOTION_EXT_WAKE, MOTION_EXT_TERRAIN, MOTION_EXT_THERMAL } MotionExtKind;

typedef struct
{
  MotionTargetDesc desc;
  MotionFieldHandle handle;
  float age;
  float cachedEnvelope;
  float radiusSq;
  float invRadius;
  bool legacyHasFlow;
  VorticleData cachedVorticle;
  FieldDesc physical;
  bool typed;
  Vector3 physicalBoundsMin, physicalBoundsMax;
  int physicalDragLawCount;
  bool physicalHasNonDrag;
  bool physicalHasPathLane;
  MotionFrameHandle frame;
  uint32_t frameRevision;
  FieldTransform localFrame;
  FieldTransform transportFrame;
  float cachedSampleAge;
  FieldTransform cachedSampleFrame;
  bool physicalBoundsCached;
  bool pressureWave;
  float waveSpeed, waveHalfWidth, waveDecayDistance;
  MotionExtKind extKind;
  int obstacleCount;
  MotionObstacleResponse obstacleResponse;
  /* Internal radii store reciprocals; public proxies use metres. */
  MotionObstacle obstacles[MOTION_MAX_FIELD_OBSTACLES];
  union {
    MotionToroidalDesc torus;
    MotionDirectionalWaveDesc directional;
    MotionThermalPlumeDesc thermal;
    struct { MotionTerrainWaveDesc desc; float x0,z0,cell; float heights[256]; unsigned char valid[256]; } terrain;
    struct { MotionWakeDesc desc; int count; bool ended; MotionWakePoint points[MOTION_WAKE_MAX_SAMPLES]; } wake;
  } ext;
} MotionTargetRuntime;

static MotionGuideRuntime s_guides[MOTION_FIELDS_MAX_GUIDES];
static MotionTargetRuntime s_targets[MOTION_FIELDS_MAX_TARGETS];

static int s_activeTargets[MOTION_FIELDS_MAX_TARGETS];
static int s_activeTargetCount = 0;

static int s_activeLegacyTargets[MOTION_FIELDS_MAX_TARGETS];
static int s_activeLegacyTargetCount = 0;

static MotionBroadphaseEntry s_physicalTargetBroadphase[MOTION_FIELDS_MAX_TARGETS];
static int s_activePhysicalTargetCount = 0;

static int s_activeGuides[MOTION_FIELDS_MAX_GUIDES];
static int s_activeGuideCount = 0;

static int s_activePhysicalGuides[MOTION_FIELDS_MAX_GUIDES];
static int s_activePhysicalGuideCount = 0;
/* Union of every physical target's padded box. A receiver outside it cannot be
 * touched by any field, so the whole per-target scan is skipped — the broadphase
 * boxes only ever save a query, and on a frame where five fields are alive but
 * the particle is somewhere else, all five still cost their bounds test. */
static Vector3 s_physicalUnionMin, s_physicalUnionMax;
static bool s_physicalUnionValid = false;
static bool s_hasDirectional = false;

static uint32_t s_generation;
static float s_time;
static float s_updateDt;
static MotionFrameRegistry s_frames;

static inline bool Motion_FiniteVector(Vector3 v)
{
  return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline bool Motion_FlowHasEffect(const MotionFlowDesc *f)
{
  return f->swirlSpeedMps != 0.0f || f->turbulenceSpeedMps > 0.0f;
}

static float Motion_Envelope(float age, float duration, float attack,
                             float fade)
{
  float w = 1.0f;
  if (attack > 0.0f)
    w *= Motion_Clamp(age / attack, 0.0f, 1.0f);
  if (fade > 0.0f)
    w *= Motion_Clamp((duration - age) / fade, 0.0f, 1.0f);
  return w * w * (3.0f - 2.0f * w);
}

static uint32_t s_gpuSceneEpoch = 1;
static uint32_t s_gpuSceneCachedEpoch = 0;
static MotionGpuScene s_gpuSceneCache;

static void Motion_RebuildBroadphase(void)
{
  ++s_gpuSceneEpoch;
  int physTCount = 0;
  s_hasDirectional = false;
  for (int idx = 0; idx < s_activeTargetCount; ++idx)
  {
    int i = s_activeTargets[idx];
    const MotionTargetRuntime *t = &s_targets[i];
    const FieldDesc *d = t->typed                   ? &t->physical
                         : t->desc.usePhysicalField ? &t->desc.physicalField
                                                    : NULL;
    if (!d || (!t->physicalHasNonDrag && t->physicalDragLawCount == 0))
      continue;
    if (t->age < d->lifetime.startDelaySec)
      continue;
    if (t->pressureWave || t->extKind == MOTION_EXT_DIRECTIONAL || t->extKind == MOTION_EXT_TERRAIN) s_hasDirectional = true;
    if (t->extKind == MOTION_EXT_WAKE && !t->ext.wake.count) continue;
    unsigned int rMask =
        d->receiverMask ? d->receiverMask : MOTION_RECEIVER_ALL_COMPONENTS;
    s_physicalTargetBroadphase[physTCount++] = (MotionBroadphaseEntry){
        .boundsMin = t->physicalBoundsMin,
        .receiverMask = rMask,
        .boundsMax = t->physicalBoundsMax,
        .runtimeIndex = i};
  }
  s_activePhysicalTargetCount = physTCount;

  int physGCount = 0;
  for (int idx = 0; idx < s_activeGuideCount; ++idx)
  {
    int i = s_activeGuides[idx];
    const MotionGuideRuntime *g = &s_guides[i];
    if (g->desc.usePhysicalField &&
        (g->physicalHasNonDrag || g->physicalDragLawCount > 0))
    {
      s_activePhysicalGuides[physGCount++] = i;
    }
  }
  s_activePhysicalGuideCount = physGCount;

  /* Union covers targets only; guides are sampled separately. */
  s_physicalUnionValid = false;
  if (physTCount > 0)
  {
    s_physicalUnionMin = s_physicalTargetBroadphase[0].boundsMin;
    s_physicalUnionMax = s_physicalTargetBroadphase[0].boundsMax;
    for (int idx = 1; idx < physTCount; ++idx)
    {
      const MotionBroadphaseEntry *b = &s_physicalTargetBroadphase[idx];
      s_physicalUnionMin.x = fminf(s_physicalUnionMin.x, b->boundsMin.x);
      s_physicalUnionMin.y = fminf(s_physicalUnionMin.y, b->boundsMin.y);
      s_physicalUnionMin.z = fminf(s_physicalUnionMin.z, b->boundsMin.z);
      s_physicalUnionMax.x = fmaxf(s_physicalUnionMax.x, b->boundsMax.x);
      s_physicalUnionMax.y = fmaxf(s_physicalUnionMax.y, b->boundsMax.y);
      s_physicalUnionMax.z = fmaxf(s_physicalUnionMax.z, b->boundsMax.z);
    }
    s_physicalUnionValid = true;
  }
}

static void Motion_RebuildActiveLists(void)
{
  int tCount = 0;
  int legacyTCount = 0;
  for (int i = 0; i < MOTION_FIELDS_MAX_TARGETS; i++)
  {
    if (s_targets[i].handle)
    {
      s_activeTargets[tCount++] = i;
      if (!s_targets[i].typed)
      {
        s_activeLegacyTargets[legacyTCount++] = i;
      }
    }
  }
  s_activeTargetCount = tCount;
  s_activeLegacyTargetCount = legacyTCount;

  int gCount = 0;
  for (int i = 0; i < MOTION_FIELDS_MAX_GUIDES; i++)
  {
    if (s_guides[i].handle)
    {
      s_activeGuides[gCount++] = i;
    }
  }
  s_activeGuideCount = gCount;

  Motion_RebuildBroadphase();
}

MotionFrameHandle MotionFrame_Create(Matrix transform)
{
  return MotionFrameRegistry_Create(&s_frames, transform);
}
bool MotionFrame_Update(MotionFrameHandle handle, Matrix transform, float dt,
                        bool discontinuity)
{
  return MotionFrameRegistry_Update(&s_frames, handle, transform, dt,
                                    discontinuity);
}
void MotionFrame_Destroy(MotionFrameHandle handle)
{
  MotionFrameRegistry_Destroy(&s_frames, handle);
}
void MotionFrame_Reset(void) { MotionFrameRegistry_Reset(&s_frames); }
bool MotionFrame_Snapshot(MotionFrameHandle handle, Vector3 offset,
                          MotionFrameSnapshot *snapshot)
{
  return MotionFrameRegistry_Snapshot(&s_frames, handle, offset, snapshot);
}

static FieldTransform Motion_ComposeFrame(const FieldTransform *parent,
                                          const FieldTransform *local)
{
  FieldTransform t = *local;
  Vector3 offset = FieldTransform_Vector(parent, local->position);
  t.position = MotionVec_Add(parent->position, offset);
  t.axisX = FieldTransform_Vector(parent, local->axisX);
  t.axisY = FieldTransform_Vector(parent, local->axisY);
  t.axisZ = FieldTransform_Vector(parent, local->axisZ);
  t.frameVelocityMps = MotionVec_Add(
      parent->frameVelocityMps,
      MotionVec_Add(MotionVec_Cross(parent->angularVelocityRadPerSec, offset),
                    FieldTransform_Vector(parent, local->frameVelocityMps)));
  t.angularVelocityRadPerSec = MotionVec_Add(
      parent->angularVelocityRadPerSec,
      FieldTransform_Vector(parent, local->angularVelocityRadPerSec));
  return t;
}

static bool Motion_UpdateBoundFrame(MotionTargetRuntime *target)
{
  if (!target->frame)
    return false;
  MotionFrameSnapshot snapshot;
  if (MotionFrame_Snapshot(target->frame, (Vector3){0}, &snapshot) &&
      MotionFrame_IsRigidTransform(&snapshot.transform))
  {
    if (target->frameRevision == snapshot.revision)
      return false;
    target->frameRevision = snapshot.revision;
    target->physical.transform =
        Motion_ComposeFrame(&snapshot.transform, &target->localFrame);
    if (snapshot.discontinuity)
    {
      target->physical.transform.frameVelocityMps = (Vector3){0};
      target->physical.transform.angularVelocityRadPerSec = (Vector3){0};
    }
  }
  else
  {
    target->frame = 0;
    target->frameRevision = 0;
    target->physical.transform.frameVelocityMps = (Vector3){0};
    target->physical.transform.angularVelocityRadPerSec = (Vector3){0};
  }
  return true;
}

static void Motion_InspectPhysicalLaws(const FieldDesc *d, int *outDragCount,
                                       bool *outHasNonDrag,
                                       bool *outHasPathLane)
{
  int dragCount = 0;
  bool hasNonDrag = d->flow.enabled;
  bool hasPathLane = false;
  bool sphereLane = d->preserveSphereOffsets && d->volume.shape == FIELD_SPHERE;
  bool tubeLane = d->preservePathLanes && d->volume.shape == FIELD_PATH_TUBE;

  for (int i = 0; i < d->forceLawCount; ++i)
  {
    ForceLawType lType = d->forceLaws[i].type;
    if (lType == FORCE_LAW_DRAG)
      dragCount++;
    else
      hasNonDrag = true;

    if ((sphereLane && lType == FORCE_LAW_MOVING_GUIDE) ||
        (tubeLane && lType == FORCE_LAW_PATH_GUIDE))
    {
      hasPathLane = true;
    }
  }
  *outDragCount = dragCount;
  *outHasNonDrag = hasNonDrag;
  *outHasPathLane = hasPathLane;
}

static void Motion_CachePhysicalTarget(MotionTargetRuntime *target)
{
  if (!target->typed)
  {
    target->cachedEnvelope =
        Motion_Envelope(target->age, target->desc.duration,
                        target->desc.attackTime, target->desc.fadeTime);
    target->radiusSq = target->desc.radius * target->desc.radius;
    target->invRadius =
        target->desc.radius > 1e-6f ? 1.0f / target->desc.radius : 0.0f;
    target->legacyHasFlow = Motion_FlowHasEffect(&target->desc.flow);
    if (target->desc.airflow.strength != 0.0f)
    {
      VorticleData vort = target->desc.airflow;
      vort.position = target->desc.center;
      vort.radius = target->desc.radius;
      vort.active = true;
      vort.maxLifetime = target->desc.duration;
      vort.lifetime = fmaxf(target->desc.duration - target->age, 0.0f);
      target->cachedVorticle = vort;
    }
  }

  const FieldDesc *d = target->typed                   ? &target->physical
                       : target->desc.usePhysicalField ? &target->desc.physicalField
                                                       : NULL;
  if (!d)
    return;

  if (target->extKind == MOTION_EXT_WAKE || target->extKind == MOTION_EXT_TERRAIN) return; /* world history bounds maintained at record time */
  FieldTransform t = FieldTrajectory_Transform(d, target->age);
  const FieldTransform previous = target->transportFrame;
  bool cached = target->physicalBoundsCached;
  target->transportFrame = t;
  target->cachedSampleAge = target->age;
  target->cachedSampleFrame = t;
  if (cached &&
      previous.position.x == t.position.x && previous.position.y == t.position.y && previous.position.z == t.position.z &&
      previous.axisX.x == t.axisX.x && previous.axisX.y == t.axisX.y && previous.axisX.z == t.axisX.z &&
      previous.axisY.x == t.axisY.x && previous.axisY.y == t.axisY.y && previous.axisY.z == t.axisY.z &&
      previous.axisZ.x == t.axisZ.x && previous.axisZ.y == t.axisZ.y && previous.axisZ.z == t.axisZ.z)
    return;

  Vector3 lo = {FLT_MAX, FLT_MAX, FLT_MAX}, hi = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
  float radius = d->volume.radiusM;
  int count = d->volume.shape == FIELD_PATH_TUBE ? d->volume.path.count
              : d->volume.shape == FIELD_CAPSULE ? 2
                                                 : 1;
  for (int i = 0; i < count; ++i)
  {
    Vector3 local = d->volume.shape == FIELD_PATH_TUBE
                        ? d->volume.path.points[i]
                    : d->volume.shape == FIELD_CAPSULE
                        ? (i ? d->volume.capsuleEnd : d->volume.capsuleStart)
                        : (Vector3){0};
    Vector3 center = MotionVec_Add(t.position, FieldTransform_Vector(&t, local));
    Vector3 extent = {radius, radius, radius};
    if (d->volume.shape == FIELD_BOX)
    {
      Vector3 e = d->volume.halfExtentsM;
      extent = (Vector3){
          fabsf(t.axisX.x) * e.x + fabsf(t.axisY.x) * e.y + fabsf(t.axisZ.x) * e.z,
          fabsf(t.axisX.y) * e.x + fabsf(t.axisY.y) * e.y + fabsf(t.axisZ.y) * e.z,
          fabsf(t.axisX.z) * e.x + fabsf(t.axisY.z) * e.y + fabsf(t.axisZ.z) * e.z};
    }
    float pad = 0.002f * MotionVec_Length(extent) + 1e-5f;
    extent.x += pad;
    extent.y += pad;
    extent.z += pad;
    lo.x = fminf(lo.x, center.x - extent.x);
    lo.y = fminf(lo.y, center.y - extent.y);
    lo.z = fminf(lo.z, center.z - extent.z);
    hi.x = fmaxf(hi.x, center.x + extent.x);
    hi.y = fmaxf(hi.y, center.y + extent.y);
    hi.z = fmaxf(hi.z, center.z + extent.z);
  }
  target->physicalBoundsMin = lo;
  target->physicalBoundsMax = hi;

  if (!cached)
    Motion_InspectPhysicalLaws(d, &target->physicalDragLawCount,
                               &target->physicalHasNonDrag,
                               &target->physicalHasPathLane);
  target->physicalBoundsCached = true;
}

static inline bool Motion_InBroadphaseBounds(const MotionBroadphaseEntry *b,
                                             Vector3 p, float padding)
{
  return p.x >= b->boundsMin.x - padding && p.x <= b->boundsMax.x + padding &&
         p.y >= b->boundsMin.y - padding && p.y <= b->boundsMax.y + padding &&
         p.z >= b->boundsMin.z - padding && p.z <= b->boundsMax.z + padding;
}

static void Motion_Trace(const char *event, MotionFieldHandle handle,
                         int detail)
{
#ifndef CORE_HEADLESS_TEST
  const char *trace = getenv("WUXING_MOTION_TRACE");
  if (trace && trace[0] && trace[0] != '0')
    TraceLog(LOG_INFO, "[MOTION] %s handle=%u detail=%d guides=%d targets=%d",
             event, handle, detail, MotionFields_GetGuideCount(),
             MotionFields_GetTargetCount());
#else
  (void)event;
  (void)handle;
  (void)detail;
#endif
}

#define MOTION_HANDLE_SLOT_MASK 0x0FFFu
#define MOTION_HANDLE_GEN_SHIFT 12

static MotionFieldHandle Motion_NewHandle(int slot)
{
  s_generation = (s_generation + 1) & 0x000fffffu;
  if (!s_generation)
    s_generation = 1;
  return (s_generation << MOTION_HANDLE_GEN_SHIFT) |
         ((uint32_t)(slot + 1) & MOTION_HANDLE_SLOT_MASK);
}

static inline MotionGuideRuntime *Motion_FindGuide(MotionFieldHandle h)
{
  int i = (int)(h & MOTION_HANDLE_SLOT_MASK) - 1;
  return h && i >= 0 && i < MOTION_FIELDS_MAX_GUIDES && s_guides[i].handle == h
             ? &s_guides[i]
             : NULL;
}

static inline MotionTargetRuntime *Motion_FindTarget(MotionFieldHandle h)
{
  int i = (int)(h & MOTION_HANDLE_SLOT_MASK) - 1 - MOTION_FIELDS_MAX_GUIDES;
  return h && i >= 0 && i < MOTION_FIELDS_MAX_TARGETS &&
                 s_targets[i].handle == h
             ? &s_targets[i]
             : NULL;
}

static inline float Motion_Profile(float start, float end, float progress)
{
  return (start > 0 ? start : 1) * (1 - progress) +
         (end > 0 ? end : 1) * progress;
}

static inline float Motion_GuideRadiusFast(const MotionGuideDesc *d,
                                           float invPathLength, float distance)
{
  return d->radius *
         Motion_Profile(d->radiusScaleStart, d->radiusScaleEnd,
                        Motion_Clamp(distance * invPathLength, 0.0f, 1.0f));
}

static void Motion_CacheGuideBounds(MotionGuideRuntime *g)
{
  const MotionGuideDesc *d = &g->desc;
  g->invPathLength = d->path.length > 1e-6f ? 1.0f / d->path.length : 0.0f;
  g->cachedEnvelope =
      Motion_Envelope(g->age, d->duration, d->attackTime, d->fadeTime);
  g->hasFlow = Motion_FlowHasEffect(&d->flow);

  float clampedDist = Motion_Clamp(g->distance, 0.0f, d->path.length);
  g->headSample = MotionPath_Sample(&d->path, clampedDist);
  g->headRadius = fmaxf(
      Motion_GuideRadiusFast(d, g->invPathLength, g->headSample.distance),
      1e-5f);
  g->endSample = MotionPath_Sample(&d->path, d->path.length);
  g->endRadius = fmaxf(
      Motion_GuideRadiusFast(d, g->invPathLength, g->endSample.distance),
      1e-5f);

  g->orbitAxisNorm = Field_NormalizeAxisOrUp(d->arrival.orbitAxis);

  g->physicalDragLawCount = 0;
  g->physicalHasNonDrag = false;
  g->physicalHasPathLane = false;
  float physExtraRadius = 0.0f;
  if (d->usePhysicalField)
  {
    Motion_InspectPhysicalLaws(&d->physicalField, &g->physicalDragLawCount,
                               &g->physicalHasNonDrag, &g->physicalHasPathLane);
    float localOffsetLen = MotionVec_Length(d->physicalField.transform.position);
    float volRad = d->physicalField.volume.shape == FIELD_BOX
                       ? MotionVec_Length(d->physicalField.volume.halfExtentsM)
                       : d->physicalField.volume.radiusM;
    physExtraRadius = localOffsetLen + volRad;
  }

  float radius =
      fmaxf(Motion_GuideRadiusFast(d, g->invPathLength, 0.0f),
            Motion_GuideRadiusFast(d, g->invPathLength, d->path.length));
  if (physExtraRadius > radius)
    radius = physExtraRadius;

  float start = 0.0f, end = d->path.length;
  if (d->formation == MOTION_FORMATION_SHELL)
  {
    Vector3 pHead = g->headSample.position;
    float rShell = fmaxf(g->headRadius, physExtraRadius);
    g->guideBoundsMin =
        (Vector3){pHead.x - rShell, pHead.y - rShell, pHead.z - rShell};
    g->guideBoundsMax =
        (Vector3){pHead.x + rShell, pHead.y + rShell, pHead.z + rShell};
    return;
  }
  else if (d->mode == MOTION_GUIDE_PULSE)
  {
    start = fmaxf(0.0f, g->distance - d->pulseLength * 0.5f);
    end = fminf(d->path.length, g->distance + d->pulseLength * 0.5f);
  }

  Vector3 lo = {FLT_MAX, FLT_MAX, FLT_MAX}, hi = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
  Vector3 pStart = MotionPath_Sample(&d->path, start).position;
  lo.x = fminf(lo.x, pStart.x - radius);
  lo.y = fminf(lo.y, pStart.y - radius);
  lo.z = fminf(lo.z, pStart.z - radius);
  hi.x = fmaxf(hi.x, pStart.x + radius);
  hi.y = fmaxf(hi.y, pStart.y + radius);
  hi.z = fmaxf(hi.z, pStart.z + radius);

  Vector3 pEnd = MotionPath_Sample(&d->path, end).position;
  lo.x = fminf(lo.x, pEnd.x - radius);
  lo.y = fminf(lo.y, pEnd.y - radius);
  lo.z = fminf(lo.z, pEnd.z - radius);
  hi.x = fmaxf(hi.x, pEnd.x + radius);
  hi.y = fmaxf(hi.y, pEnd.y + radius);
  hi.z = fmaxf(hi.z, pEnd.z + radius);

  for (int j = 0; j < d->path.count; ++j)
  {
    if (d->path.distance[j] >= start && d->path.distance[j] <= end)
    {
      Vector3 pt = d->path.points[j];
      lo.x = fminf(lo.x, pt.x - radius);
      lo.y = fminf(lo.y, pt.y - radius);
      lo.z = fminf(lo.z, pt.z - radius);
      hi.x = fmaxf(hi.x, pt.x + radius);
      hi.y = fmaxf(hi.y, pt.y + radius);
      hi.z = fmaxf(hi.z, pt.z + radius);
    }
  }
  g->guideBoundsMin = lo;
  g->guideBoundsMax = hi;
}

static inline bool Motion_InGuideBounds(const MotionGuideRuntime *g, Vector3 p)
{
  return p.x >= g->guideBoundsMin.x && p.x <= g->guideBoundsMax.x &&
         p.y >= g->guideBoundsMin.y && p.y <= g->guideBoundsMax.y &&
         p.z >= g->guideBoundsMin.z && p.z <= g->guideBoundsMax.z;
}

static float Motion_GuideWeightFromProjection(const MotionGuideRuntime *g,
                                              Vector3 p,
                                              const MotionReceiver *r,
                                              const MotionPathSample *proj)
{
  if (r->arrived)
    return 1.0f;
  MotionPathSample f;
  float radius;
  if (g->desc.formation == MOTION_FORMATION_SHELL)
  {
    f = g->headSample;
    radius = g->headRadius;
  }
  else
  {
    f = proj ? *proj
             : MotionPath_Project(&g->desc.path, p, r->segment, r->segment + 2);
    radius = fmaxf(
        Motion_GuideRadiusFast(&g->desc, g->invPathLength, f.distance), 1e-5f);
  }

  const float core = 0.65f;
  const float invOneMinusCore = 1.0f / (1.0f - 0.65f);
  Vector3 diff = MotionVec_Sub(p, f.position);
  float distSq = MotionVec_Dot(diff, diff);
  float coreRadius = radius * core;
  float weight = 1.0f;

  if (distSq > coreRadius * coreRadius)
  {
    float dist = sqrtf(distSq);
    float x = Motion_Clamp((dist / radius - core) * invOneMinusCore, 0.0f, 1.0f);
    weight = 1.0f - x * x * (3.0f - 2.0f * x);
  }

  if (g->desc.mode == MOTION_GUIDE_PULSE &&
      g->desc.formation == MOTION_FORMATION_STREAM)
  {
    float edge = fabsf(f.distance - g->distance) /
                 fmaxf(g->desc.pulseLength * 0.5f, 0.005f);
    if (edge > core)
    {
      float x = Motion_Clamp((edge - core) * invOneMinusCore, 0.0f, 1.0f);
      weight *= 1.0f - x * x * (3.0f - 2.0f * x);
    }
  }
  return weight;
}

static void Motion_PublishWind(void)
{
  const int maxSources = MOTION_FIELDS_MAX_GUIDES * 9;
  VorticleData sources[MOTION_FIELDS_MAX_GUIDES * 9];
  int count = 0;
  for (int idx = 0; idx < s_activeGuideCount && count < maxSources; ++idx)
  {
    MotionGuideRuntime *g = &s_guides[s_activeGuides[idx]];
    MotionGuideDesc *d = &g->desc;
    if (!g->handle || !d->affectWind)
      continue;
    int nodes = d->mode == MOTION_GUIDE_PULSE ? 1 : 3;
    float envelope = g->cachedEnvelope;
    if (envelope <= 0.0f)
      continue;
    for (int node = 0; node < nodes && count < maxSources; ++node)
    {
      float distance =
          nodes == 1 ? g->distance : d->path.length * (node + 0.5f) / nodes;
      MotionPathSample f =
          nodes == 1 ? g->headSample : MotionPath_Sample(&d->path, distance);
      float radius = fmaxf(
          Motion_GuideRadiusFast(d, g->invPathLength, distance), 1e-4f);
      float speeds[] = {
          d->speed * Motion_Profile(d->speedScaleStart, d->speedScaleEnd,
                                    distance * g->invPathLength),
          d->flow.swirlSpeedMps, d->flow.turbulenceSpeedMps};
      for (int component = 0; component < 3 && count < maxSources; ++component)
      {
        if (speeds[component] == 0.0f)
          continue;
        sources[count++] = (VorticleData){
            .position = f.position,
            .direction =
                component == 2 ? (Vector3){1.0f / radius, 1.0f, 0.0f} : f.tangent,
            .radius = radius,
            .strength = speeds[component] * envelope,
            .type = component == 0   ? VORTICLE_LINEAR_GUST
                    : component == 1 ? VORTICLE_VORTEX
                                     : VORTICLE_TURBULENCE,
            .lifetime = 1,
            .maxLifetime = 1,
            .active = true};
      }
    }
  }

  /* P4.1: Publish bounded wind airflow from typed martial-arts fields so Wind-only
   * receivers (trees, cloth fallback, trails, water) respond cohesively without
   * duplicating direct MotionFields sampling. */
  const unsigned int kWindBridgeMask =
      MOTION_RECEIVER_FOLIAGE | MOTION_RECEIVER_CLOTH |
      MOTION_RECEIVER_WATER | MOTION_RECEIVER_FOG;
  for (int idx = 0; idx < s_activeTargetCount && count < maxSources; ++idx)
  {
    const MotionTargetRuntime *t = &s_targets[s_activeTargets[idx]];
    if (!t->handle || !t->typed)
      continue;
    const FieldDesc *d = &t->physical;
    const unsigned int mask = d->receiverMask ? d->receiverMask : MOTION_RECEIVER_ALL_COMPONENTS;
    if ((mask & kWindBridgeMask) == 0u)
      continue;
    const float lifeW = FieldLifetime_Weight(&d->lifetime, t->age);
    if (!(lifeW > 0.01f))
      continue;
    const float lifeAge = t->age - d->lifetime.startDelaySec;
    if (lifeAge < 0.0f)
      continue;
    const float dur = fmaxf(d->lifetime.durationSec, 0.05f);
    const float remaining = fmaxf(0.01f, dur - lifeAge);

    if (t->pressureWave)
    {
      const float maxR = fmaxf(t->waveSpeed * dur + t->waveHalfWidth, 0.5f);
      const float peakF = d->forceLawCount > 0 ? fabsf(d->forceLaws[0].magnitudeNewtons) : 16.0f;
      const float strength = Motion_Clamp(peakF * 0.45f * lifeW, 0.0f, 28.0f);
      if (strength > 0.05f && isfinite(maxR))
      {
        sources[count++] = (VorticleData){
            .position = t->transportFrame.position,
            .direction = {1.0f, 0.0f, 0.0f},
            .radius = maxR,
            .strength = strength,
            .type = VORTICLE_RADIAL_BLAST,
            .lifetime = remaining,
            .maxLifetime = dur,
            .active = true};
      }
    }
    else if (t->extKind == MOTION_EXT_DIRECTIONAL)
    {
      const MotionDirectionalWaveDesc *w = &t->ext.directional;
      const float front = w->speedMps * lifeAge;
      const float u = w->durationSec > 1e-4f ? Motion_Clamp(lifeAge / w->durationSec, 0.0f, 1.0f) : 0.0f;
      const float coneR = fmaxf(w->startRadiusM + (w->endRadiusM - w->startRadiusM) * u, 0.5f);
      const Vector3 dir = FieldTransform_Vector(&t->transportFrame, w->axis);
      const Vector3 pos = {
          t->transportFrame.position.x + dir.x * front,
          t->transportFrame.position.y + dir.y * front,
          t->transportFrame.position.z + dir.z * front};
      const float strength = Motion_Clamp(fabsf(w->peakForceN) * 0.5f * lifeW, 0.0f, 28.0f);
      if (strength > 0.05f && Motion_FiniteVector(pos) && Motion_FiniteVector(dir))
      {
        sources[count++] = (VorticleData){
            .position = pos,
            .direction = dir,
            .radius = fmaxf(coneR, w->halfWidthM),
            .strength = strength,
            .type = VORTICLE_LINEAR_GUST,
            .lifetime = remaining,
            .maxLifetime = dur,
            .active = true};
      }
    }
    else if (t->extKind == MOTION_EXT_TERRAIN)
    {
      const MotionTerrainWaveDesc *w = &t->ext.terrain.desc;
      const float maxR = fmaxf(w->speedMps * dur + w->halfWidthM, 0.5f);
      const float strength = Motion_Clamp(fabsf(w->peakForceN) * 0.45f * lifeW, 0.0f, 28.0f);
      if (strength > 0.05f && isfinite(maxR))
      {
        sources[count++] = (VorticleData){
            .position = w->origin,
            .direction = {1.0f, 0.0f, 0.0f},
            .radius = maxR,
            .strength = strength,
            .type = VORTICLE_RADIAL_BLAST,
            .lifetime = remaining,
            .maxLifetime = dur,
            .active = true};
      }
    }
    else if (t->extKind == MOTION_EXT_TOROIDAL)
    {
      const MotionToroidalDesc *tr = &t->ext.torus;
      const float r = fmaxf(tr->majorRadiusM + tr->tubeRadiusM + tr->expansionMps * lifeAge, 0.5f);
      const float speed = fmaxf(fabsf(tr->swirlMps), fabsf(tr->circulationMps));
      const float strength = Motion_Clamp(speed * lifeW, 0.0f, 28.0f);
      const Vector3 axis = FieldTransform_Vector(&t->transportFrame, tr->axis);
      const Vector3 pos = {
          t->transportFrame.position.x + axis.x * (tr->travelSpeedMps * lifeAge),
          t->transportFrame.position.y + axis.y * (tr->travelSpeedMps * lifeAge),
          t->transportFrame.position.z + axis.z * (tr->travelSpeedMps * lifeAge)};
      if (strength > 0.05f && Motion_FiniteVector(pos) && Motion_FiniteVector(axis))
      {
        sources[count++] = (VorticleData){
            .position = pos,
            .direction = axis,
            .radius = r,
            .strength = strength,
            .type = VORTICLE_VORTEX,
            .lifetime = remaining,
            .maxLifetime = dur,
            .active = true};
      }
    }
    else if (t->extKind == MOTION_EXT_THERMAL)
    {
      const MotionThermalPlumeDesc *th = &t->ext.thermal;
      const float r = fmaxf(fmaxf(th->baseRadiusM, th->topRadiusM), 0.5f);
      const float strength = Motion_Clamp(th->updraftMps * lifeW, 0.0f, 28.0f);
      const Vector3 axis = FieldTransform_Vector(&t->transportFrame, th->axis);
      const Vector3 pos = {
          t->transportFrame.position.x + axis.x * (th->heightM * 0.45f),
          t->transportFrame.position.y + axis.y * (th->heightM * 0.45f),
          t->transportFrame.position.z + axis.z * (th->heightM * 0.45f)};
      if (strength > 0.05f && Motion_FiniteVector(pos) && Motion_FiniteVector(axis))
      {
        sources[count++] = (VorticleData){
            .position = pos,
            .direction = axis,
            .radius = r,
            .strength = strength,
            .type = VORTICLE_LINEAR_GUST,
            .lifetime = remaining,
            .maxLifetime = dur,
            .active = true};
      }
    }
    else if (t->extKind == MOTION_EXT_WAKE && t->ext.wake.count >= 2)
    {
      const int n = t->ext.wake.count;
      const MotionWakePoint *a = &t->ext.wake.points[n - 2];
      const MotionWakePoint *b = &t->ext.wake.points[n - 1];
      if (!b->breakBefore)
      {
        Vector3 dir = {b->position.x - a->position.x, b->position.y - a->position.y, b->position.z - a->position.z};
        const float dirLen = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        if (dirLen > 1e-4f)
        {
          dir.x /= dirLen; dir.y /= dirLen; dir.z /= dirLen;
          const float velMag = sqrtf(b->velocity.x * b->velocity.x + b->velocity.y * b->velocity.y + b->velocity.z * b->velocity.z);
          const float strength = Motion_Clamp(velMag * fabsf(t->ext.wake.desc.velocityScale) * lifeW, 0.0f, 28.0f);
          if (strength > 0.05f)
          {
            sources[count++] = (VorticleData){
                .position = b->position,
                .direction = dir,
                .radius = fmaxf(t->ext.wake.desc.radiusM, 0.5f),
                .strength = strength,
                .type = VORTICLE_LINEAR_GUST,
                .lifetime = fmaxf(0.05f, t->ext.wake.desc.tailLifetimeSec),
                .maxLifetime = fmaxf(0.05f, t->ext.wake.desc.tailLifetimeSec),
                .active = true};
          }
        }
      }
    }
    else if (d->flow.enabled && fabsf(d->flow.procedural.swirlSpeedMps) > 0.1f && d->volume.radiusM > 0.25f)
    {
      const float strength = Motion_Clamp(fabsf(d->flow.procedural.swirlSpeedMps) * lifeW, 0.0f, 28.0f);
      const Vector3 axis = FieldTransform_Vector(&t->transportFrame, d->flow.axis);
      if (strength > 0.05f && Motion_FiniteVector(axis))
      {
        sources[count++] = (VorticleData){
            .position = t->transportFrame.position,
            .direction = axis,
            .radius = d->volume.radiusM,
            .strength = strength,
            .type = VORTICLE_VORTEX,
            .lifetime = remaining,
            .maxLifetime = dur,
            .active = true};
      }
    }
  }
  Wind_SetMotionAirflow(sources, count);
}

MotionGuideDesc MotionGuide_Default(void)
{
  MotionGuideDesc d = {0};
  d.duration = 4;
  d.radius = 1.5f;
  d.pulseLength = 2;
  d.speed = 4;
  d.maxForceNewtons = 0.32f;
  d.receiverMask = MOTION_RECEIVER_ALL;
  d.arrival.radius = 0.25f;
  d.arrival.orbitRadius = 0.8f;
  d.arrival.orbitAxis = (Vector3){0, 1, 0};
  return d;
}

MotionTargetDesc MotionTarget_Default(void)
{
  MotionTargetDesc d = {0};
  d.duration = 2;
  d.radius = 3;
  d.receiverMask = MOTION_RECEIVER_ALL;
  return d;
}

void MotionFields_Reset(void)
{
  memset(s_guides, 0, sizeof(s_guides));
  memset(s_targets, 0, sizeof(s_targets));
  s_activeTargetCount = 0;
  s_activeLegacyTargetCount = 0;
  s_activePhysicalTargetCount = 0;
  s_activeGuideCount = 0;
  s_activePhysicalGuideCount = 0;
  s_physicalUnionValid = false;
  s_hasDirectional = false;
  s_time = 0;
  s_updateDt = 0;
  ++s_gpuSceneEpoch;
  Wind_SetMotionAirflow(NULL, 0);
}

void MotionFields_Update(float dt)
{
  if (!isfinite(dt) || dt <= 0)
    return;
  s_time += dt;
  if (!isfinite(s_time)) s_time = 0.0f;
  s_updateDt = dt;
  bool expired = false;
  for (int idx = 0; idx < s_activeGuideCount; ++idx)
  {
    int i = s_activeGuides[idx];
    if (s_guides[i].handle)
    {
      float invLen = s_guides[i].desc.path.length > 1e-6f
                         ? 1.0f / s_guides[i].desc.path.length
                         : 0.0f;
      s_guides[i].distance = fminf(
          s_guides[i].desc.path.length,
          s_guides[i].distance +
              dt * s_guides[i].desc.speed *
                  Motion_Profile(s_guides[i].desc.speedScaleStart,
                                 s_guides[i].desc.speedScaleEnd,
                                 s_guides[i].distance * invLen));
      s_guides[i].age += dt;
      if (s_guides[i].age >= s_guides[i].desc.duration)
        { s_guides[i].handle = 0; expired = true; }
      else
        Motion_CacheGuideBounds(&s_guides[i]);
    }
  }
  for (int idx = 0; idx < s_activeTargetCount; ++idx)
  {
    int i = s_activeTargets[idx];
    if (s_targets[i].handle)
    {
      float previousAge = s_targets[i].age;
      s_targets[i].age += dt;
      float maxAge = s_targets[i].typed
                         ? s_targets[i].physical.lifetime.startDelaySec +
                               s_targets[i].physical.lifetime.durationSec
                         : s_targets[i].desc.duration;
      if (!isfinite(s_targets[i].age) || (s_targets[i].age >= maxAge &&
          ((!s_targets[i].pressureWave && s_targets[i].extKind != MOTION_EXT_DIRECTIONAL && s_targets[i].extKind != MOTION_EXT_TERRAIN) || previousAge >= maxAge)))
        { s_targets[i].handle = 0; expired = true; }
      else
      {
        Motion_UpdateBoundFrame(&s_targets[i]);
        Motion_CachePhysicalTarget(&s_targets[i]);
      }
    }
  }
  if (expired) Motion_RebuildActiveLists();
  else Motion_RebuildBroadphase();
  Motion_PublishWind();
}

void MotionFields_RefreshFrames(void)
{
  bool changed = false;
  for (int idx = 0; idx < s_activeTargetCount; idx++)
  {
    int i = s_activeTargets[idx];
    if (s_targets[i].handle && Motion_UpdateBoundFrame(&s_targets[i]))
    {
      Motion_CachePhysicalTarget(&s_targets[i]);
      changed = true;
    }
  }
  if (changed)
  {
    Motion_RebuildBroadphase();
    Motion_PublishWind();
  }
}

/* All registry-owned path data is canonicalized, including nested legacy fields. */
static void Motion_CanonicalizePhysicalPaths(FieldDesc *d)
{
  if (d->volume.shape == FIELD_PATH_TUBE)
    (void)MotionPath_Build(&d->volume.path, d->volume.path.points, d->volume.path.count);
  if (d->trajectory.mode == FIELD_TRAJECTORY_PATH)
    (void)MotionPath_Build(&d->trajectory.path, d->trajectory.path.points, d->trajectory.path.count);
}

static bool Motion_ValidPhysical(const FieldDesc *d);

static bool Motion_ValidLegacyLayers(const ForceField *f)
{
  if (f->layerCount < 0 || f->layerCount > FORCE_FIELD_MAX_LAYERS)
    return false;
  for (int i = 0; i < f->layerCount; ++i)
  {
    const ForceLayer *l = &f->layers[i];
    if (l->type < FORCE_GRAVITY_DIR || l->type > FORCE_VORTEX_AXIS || l->type == FORCE_VISCOSITY ||
        !Motion_FiniteVector(l->origin) || !Motion_FiniteVector(l->direction) ||
        !isfinite(l->strength) || !isfinite(l->radius) || !isfinite(l->falloff) ||
        !isfinite(l->noiseScale) || !isfinite(l->noiseSpeed))
      return false;
  }
  return true;
}

static bool Motion_ValidTarget(const MotionTargetDesc *d)
{
  return d && Motion_ValidLegacyLayers(&d->field) &&
         (!d->usePhysicalField || Motion_ValidPhysical(&d->physicalField)) &&
         isfinite(d->duration) && d->duration > 0 && isfinite(d->radius) &&
         d->radius > 0 && d->field.layerCount >= 0 &&
         d->field.layerCount <= FORCE_FIELD_MAX_LAYERS &&
         Motion_FiniteVector(d->center) && Motion_FiniteVector(d->flowAxis) &&
         MotionFlow_IsValid(&d->flow) && isfinite(d->airflow.strength) &&
         Motion_FiniteVector(d->airflow.direction) &&
         isfinite(d->airflow.inwardPull) &&
         d->airflow.type >= VORTICLE_LINEAR_GUST &&
         d->airflow.type <= VORTICLE_TURBULENCE && isfinite(d->attackTime) &&
         d->attackTime >= 0 && isfinite(d->fadeTime) && d->fadeTime >= 0;
}

MotionFieldHandle MotionFields_CreateGuide(const MotionGuideDesc *d)
{
  if (!d || !Motion_ValidLegacyLayers(&d->field) ||
      (d->usePhysicalField && !Motion_ValidPhysical(&d->physicalField)) ||
      !isfinite(d->controller.maxForceNewtons) ||
      d->controller.maxForceNewtons < 0 ||
      !isfinite(d->controller.dampingRatio) || d->controller.dampingRatio < 0 ||
      !isfinite(d->duration) || d->duration <= 0 || !isfinite(d->radius) ||
      d->radius <= 0 || !isfinite(d->speed) || d->speed <= 0 ||
      !isfinite(d->maxForceNewtons) || d->maxForceNewtons <= 0 ||
      d->field.layerCount < 0 || d->field.layerCount > FORCE_FIELD_MAX_LAYERS ||
      d->formation < MOTION_FORMATION_STREAM ||
      d->formation > MOTION_FORMATION_SHELL ||
      d->mode < MOTION_GUIDE_SUSTAINED || d->mode > MOTION_GUIDE_PULSE ||
      !isfinite(d->pulseLength) || d->pulseLength <= 0 ||
      !isfinite(d->radiusScaleStart) || d->radiusScaleStart < 0 ||
      !isfinite(d->radiusScaleEnd) || d->radiusScaleEnd < 0 ||
      !isfinite(d->speedScaleStart) || d->speedScaleStart < 0 ||
      !isfinite(d->speedScaleEnd) || d->speedScaleEnd < 0 ||
      !MotionFlow_IsValid(&d->flow) || !MotionFlow_IsValid(&d->arrival.flow) ||
      !Motion_FiniteVector(d->arrival.orbitAxis) ||
      !Motion_FiniteVector(d->arrival.impulseNs) ||
      !isfinite(d->arrival.orbitRadius) || d->arrival.orbitRadius < 0 ||
      !isfinite(d->attackTime) || d->attackTime < 0 || !isfinite(d->fadeTime) ||
      d->fadeTime < 0 || d->arrival.targetCount < 0 ||
      d->arrival.targetCount > MOTION_ARRIVAL_MAX_TARGETS ||
      d->arrival.mode < MOTION_ARRIVAL_RELEASE ||
      d->arrival.mode > MOTION_ARRIVAL_ORBIT || !isfinite(d->arrival.radius) ||
      d->arrival.radius <= 0)
    return 0;
  for (int i = 0; i < d->arrival.targetCount; i++)
    if (!Motion_ValidTarget(&d->arrival.targets[i]))
      return 0;
  MotionPath checked;
  if (!MotionPath_Build(&checked, d->path.points, d->path.count))
    return 0;
  for (int i = 0; i < MOTION_FIELDS_MAX_GUIDES; i++)
    if (!s_guides[i].handle)
    {
      s_guides[i] =
          (MotionGuideRuntime){.desc = *d, .handle = Motion_NewHandle(i)};
      s_guides[i].desc.path = checked;
      if (d->usePhysicalField)
        Motion_CanonicalizePhysicalPaths(&s_guides[i].desc.physicalField);
      for (int j=0; j<d->arrival.targetCount; ++j)
        if (s_guides[i].desc.arrival.targets[j].usePhysicalField)
          Motion_CanonicalizePhysicalPaths(&s_guides[i].desc.arrival.targets[j].physicalField);
      if (s_guides[i].desc.controller.maxForceNewtons <= 0)
        s_guides[i].desc.controller = (GuideController){d->maxForceNewtons, 1};
      if (!s_guides[i].desc.receiverMask)
        s_guides[i].desc.receiverMask = MOTION_RECEIVER_ALL_COMPONENTS;
      Motion_CacheGuideBounds(&s_guides[i]);
      Motion_RebuildActiveLists();
      Motion_PublishWind();
      Motion_Trace("guide_created", s_guides[i].handle, (int)d->mode);
      return s_guides[i].handle;
    }
  return 0;
}

MotionFieldHandle MotionFields_CreateTarget(const MotionTargetDesc *d)
{
  if (!Motion_ValidTarget(d))
    return 0;
  for (int i = 0; i < MOTION_FIELDS_MAX_TARGETS; i++)
    if (!s_targets[i].handle)
    {
      s_targets[i] = (MotionTargetRuntime){
          .desc = *d, .handle = Motion_NewHandle(MOTION_FIELDS_MAX_GUIDES + i)};
      if (d->usePhysicalField)
        Motion_CanonicalizePhysicalPaths(&s_targets[i].desc.physicalField);
      if (!s_targets[i].desc.receiverMask)
        s_targets[i].desc.receiverMask = MOTION_RECEIVER_ALL_COMPONENTS;
      Motion_CachePhysicalTarget(&s_targets[i]);
      Motion_RebuildActiveLists();
      Motion_Trace(
          "target_created", s_targets[i].handle,
          (d->field.layerCount > 0 ? 1 : 0) |
              (d->airflow.strength != 0 ? 2 : 0) |
              (d->flow.swirlSpeedMps != 0 || d->flow.turbulenceSpeedMps > 0
                   ? 4
                   : 0));
      return s_targets[i].handle;
    }
  return 0;
}

bool MotionFields_IsAlive(MotionFieldHandle h)
{
  MotionTargetRuntime *t = Motion_FindTarget(h);
  if (Motion_FindGuide(h)) return true;
  if (!t) return false;
  if (!t->pressureWave && t->extKind != MOTION_EXT_DIRECTIONAL && t->extKind != MOTION_EXT_TERRAIN)
    return true;
  float maxAge = t->physical.lifetime.startDelaySec + t->physical.lifetime.durationSec;
  return t->age < maxAge;
}

void MotionFields_Stop(MotionFieldHandle h)
{
  MotionGuideRuntime *g = Motion_FindGuide(h);
  MotionTargetRuntime *t = Motion_FindTarget(h);
  if (!g && !t) return;
  if (g)
    g->handle = 0;
  if (t)
    t->handle = 0;
  Motion_RebuildActiveLists();
  Motion_PublishWind();
}

int MotionFields_GetGuideCount(void) { return s_activeGuideCount; }
int MotionFields_GetTargetCount(void) { return s_activeTargetCount; }

static bool Motion_InGuide(const MotionGuideRuntime *g, Vector3 p,
                           MotionPathSample *projection)
{
  if (!Motion_InGuideBounds(g, p))
    return false;

  if (g->desc.formation == MOTION_FORMATION_SHELL)
  {
    Vector3 diffCentre = MotionVec_Sub(p, g->headSample.position);
    if (MotionVec_Dot(diffCentre, diffCentre) > g->headRadius * g->headRadius)
      return false;
    *projection = g->headSample;
    return true;
  }

  *projection = MotionPath_Project(&g->desc.path, p, 0, g->desc.path.count - 2);
  float rProj =
      Motion_GuideRadiusFast(&g->desc, g->invPathLength, projection->distance);
  Vector3 diffProj = MotionVec_Sub(p, projection->position);
  if (MotionVec_Dot(diffProj, diffProj) > rProj * rProj)
    return false;

  if (g->desc.mode == MOTION_GUIDE_PULSE)
  {
    float centre = Motion_Clamp(g->distance, 0.0f, g->desc.path.length);
    if (fabsf(projection->distance - centre) >
        fmaxf(g->desc.pulseLength, 0.01f) * 0.5f)
      return false;
  }
  return true;
}

static void MotionFields_CaptureWithSample(const MotionGuideRuntime *g,
                                           Vector3 p,
                                           const MotionPathSample *sample,
                                           MotionReceiver *r)
{
  MotionPathSample f =
      (g->desc.formation == MOTION_FORMATION_SHELL) ? g->headSample : *sample;
  r->guide = g->handle;
  r->localOffset = (Vector3){0};
  r->distance = f.distance;
  r->flowTime = 0;
  r->segment = f.segment;
  r->arrived = false;
  if (g->desc.formation == MOTION_FORMATION_SHELL)
  {
    r->localOffset =
        MotionPath_LocalOffset(f, MotionVec_Limit(MotionVec_Sub(p, f.position),
                                                  g->desc.radius * 0.9f));
  }
  else if (g->desc.formation == MOTION_FORMATION_STREAM &&
           g->desc.preserveStreamLanes)
  {
    float rad =
        Motion_GuideRadiusFast(&g->desc, g->invPathLength, f.distance) * 0.6f;
    r->localOffset = MotionPath_LocalOffset(
        f, MotionVec_Limit(MotionVec_Sub(p, f.position), rad));
    r->localOffset.x = 0;
  }
}

bool MotionFields_Capture(MotionFieldHandle h, Vector3 p, MotionReceiver *r)
{
  MotionGuideRuntime *g = Motion_FindGuide(h);
  if (!g || !r)
    return false;
  MotionPathSample f = (g->desc.formation == MOTION_FORMATION_SHELL)
                           ? g->headSample
                           : MotionPath_Project(&g->desc.path, p, 0,
                                                g->desc.path.count - 2);
  MotionFields_CaptureWithSample(g, p, &f, r);
  return true;
}

static void MotionReceiver_ClearGuide(MotionReceiver *r)
{
  if (!r)
    return;
  r->guide = 0;
  r->localOffset = (Vector3){0};
  r->distance = 0;
  r->flowTime = 0;
  r->segment = 0;
  r->arrived = false;
}

static Vector3 Motion_RotateLane(MotionPathSample f, Vector3 local,
                                 const MotionFlowDesc *flow, float radius,
                                 float age)
{
  if (flow->swirlSpeedMps == 0.0f)
    return MotionPath_WorldOffset(f, local);
  float radial = sqrtf(local.y * local.y + local.z * local.z);
  float angle = flow->swirlSpeedMps / fmaxf(radius, 1e-5f) *
                MotionFlow_Band(radial, radius) * age;
  float c = cosf(angle), sn = sinf(angle);
  return MotionPath_WorldOffset(f,
                                (Vector3){local.x, local.y * c - local.z * sn,
                                          local.y * sn + local.z * c});
}

static Vector3 Motion_GuideForceEx(MotionGuideRuntime *g, Vector3 p, Vector3 v,
                                   float massKg, float dt, MotionReceiver *r,
                                   const MotionPathSample *preProjected,
                                   float *outEffectiveWeight,
                                   MotionPathSample *outPathSample)
{
  MotionGuideDesc *d = &g->desc;
  if (outEffectiveWeight)
    *outEffectiveWeight = 0.0f;
  if (r->arrived && (d->arrival.mode == MOTION_ARRIVAL_RELEASE ||
                     d->arrival.mode == MOTION_ARRIVAL_DESTROY))
    return (Vector3){0};

  r->flowTime += dt;
  MotionPathSample projSample;
  MotionPathSample f;
  Vector3 goal, desired, feedForward = {0};
  bool transverseOnly = false;
  float radius;

  if (r->arrived)
  {
    f = g->endSample;
    projSample = f;
    radius = g->endRadius;
    Vector3 axis = g->orbitAxisNorm;
    Vector3 initial = MotionPath_WorldOffset(f, r->localOffset);
    Vector3 radialOffset = MotionFlow_Radial(initial, (Vector3){0}, axis);
    float omega = d->arrival.flow.swirlSpeedMps / radius *
                  MotionFlow_Band(MotionVec_Length(initial), radius);
    float angle = omega * r->flowTime;
    Vector3 offset = MotionVec_Add(
        MotionVec_Sub(initial, radialOffset),
        MotionVec_Add(
            MotionVec_Scale(radialOffset, cosf(angle)),
            MotionVec_Scale(MotionVec_Cross(axis, radialOffset), sinf(angle))));
    feedForward = MotionVec_Scale(
        MotionFlow_Radial(offset, (Vector3){0}, axis), -massKg * omega * omega);
    goal = MotionVec_Add(f.position, offset);
    desired = Motion_FlowHasEffect(&d->arrival.flow)
                  ? MotionFlow_Evaluate(&d->arrival.flow, p, f.position,
                                        d->arrival.orbitAxis, radius, s_time,
                                        MOTION_FLOW_SPHERE)
                  : (Vector3){0};
    if (d->arrival.mode == MOTION_ARRIVAL_ORBIT)
    {
      Vector3 radial = MotionFlow_Radial(p, f.position, axis);
      if (MotionVec_Dot(radial, radial) < 1e-6f)
        radial = MotionPath_TransportNormal((Vector3){1, 0, 0}, axis, axis);
      radial = MotionVec_Normalize(radial);
      float orbitRadius = fmaxf(d->arrival.orbitRadius, 0.05f);
      goal = MotionVec_Add(f.position, MotionVec_Scale(radial, orbitRadius));
      MotionFlowDesc noise = d->arrival.flow;
      noise.swirlSpeedMps = 0;
      Vector3 turb =
          noise.turbulenceSpeedMps > 0.0f
              ? MotionFlow_Evaluate(&noise, p, f.position, axis, radius, s_time,
                                    MOTION_FLOW_SPHERE)
              : (Vector3){0};
      desired = MotionVec_Add(
          MotionVec_Scale(MotionVec_Cross(axis, radial),
                          d->arrival.flow.swirlSpeedMps),
          turb);
      feedForward = MotionVec_Scale(
          radial, -massKg * d->arrival.flow.swirlSpeedMps *
                      d->arrival.flow.swirlSpeedMps / orbitRadius);
    }
  }
  else
  {
    if (d->formation == MOTION_FORMATION_SHELL)
    {
      projSample = g->headSample;
      r->distance = g->headSample.distance;
      r->segment = g->headSample.segment;
      f = g->headSample;
      radius = g->headRadius;
    }
    else
    {
      projSample =
          preProjected
              ? *preProjected
              : MotionPath_Project(&d->path, p, r->segment, r->segment + 2);
      r->distance = fmaxf(r->distance, projSample.distance);
      r->segment = projSample.segment;
      float s = r->distance + d->radius * 0.25f;
      f = MotionPath_Sample(&d->path, s);
      radius = fmaxf(
          Motion_GuideRadiusFast(d, g->invPathLength, f.distance), 1e-5f);
    }

    Vector3 offset =
        Motion_RotateLane(f, r->localOffset, &d->flow, radius, r->flowTime);
    goal = MotionVec_Add(f.position, offset);
    float speed =
        d->speed * Motion_Profile(d->speedScaleStart, d->speedScaleEnd,
                                  f.distance * g->invPathLength);
    if (f.distance >= d->path.length - 0.01f)
      speed = 0;
    Vector3 flowVel =
        g->hasFlow ? MotionFlow_Evaluate(&d->flow, p, f.position, f.tangent,
                                         radius, s_time, MOTION_FLOW_TUBE)
                   : (Vector3){0};
    desired = MotionVec_Add(MotionVec_Scale(f.tangent, speed), flowVel);
    transverseOnly = d->formation == MOTION_FORMATION_STREAM &&
                     f.distance < d->path.length - 0.01f;
    if (d->flow.swirlSpeedMps != 0.0f && MotionVec_Dot(offset, offset) > 0.0f)
    {
      Vector3 radial = MotionFlow_Radial(goal, f.position, f.tangent);
      float omega = d->flow.swirlSpeedMps / radius *
                    MotionFlow_Band(MotionVec_Length(radial), radius);
      feedForward = MotionVec_Scale(radial, -massKg * omega * omega);
    }
  }

  if (outPathSample)
    *outPathSample = projSample;

  float stiffness =
      d->controller.maxForceNewtons / fmaxf(radius * 0.25f, 0.001f);
  float damping = 2.0f * d->controller.dampingRatio * sqrtf(stiffness * massKg);
  Vector3 error = MotionVec_Sub(goal, p), dv = MotionVec_Sub(desired, v);
  Vector3 along = {0};
  float invMass = 1.0f / massKg;
  if (transverseOnly)
  {
    error = MotionVec_Sub(
        error, MotionVec_Scale(f.tangent, MotionVec_Dot(error, f.tangent)));
    Vector3 tangentDv =
        MotionVec_Scale(f.tangent, MotionVec_Dot(dv, f.tangent));
    along =
        MotionVec_Scale(tangentDv, damping / (1.0f + damping * dt * invMass));
    dv = MotionVec_Sub(dv, tangentDv);
  }
  Vector3 force = MotionVec_Scale(
      MotionVec_Add(
          MotionVec_Add(
              MotionVec_Scale(MotionVec_Add(error, MotionVec_Scale(dv, dt)),
                              stiffness),
              MotionVec_Scale(dv, damping)),
          feedForward),
      1.0f / (1.0f + damping * dt * invMass + stiffness * dt * dt * invMass));
  force = MotionVec_Add(force, along);

  float effWeight =
      g->cachedEnvelope * Motion_GuideWeightFromProjection(g, p, r, &projSample);
  if (outEffectiveWeight)
    *outEffectiveWeight = effWeight;
  return MotionVec_Scale(MotionVec_Limit(force, d->controller.maxForceNewtons),
                         effWeight);
}

static void Motion_SampleTargets(Vector3 p, Vector3 v, unsigned int mask,
                                 MotionFieldSample *out)
{
  for (int idx = 0; idx < s_activeLegacyTargetCount; idx++)
  {
    MotionTargetRuntime *t = &s_targets[s_activeLegacyTargets[idx]];
    MotionTargetDesc *d = &t->desc;
    if (!(d->receiverMask & mask) || t->cachedEnvelope <= 0.0f)
      continue;
    Vector3 diff = MotionVec_Sub(p, d->center);
    float distSq = MotionVec_Dot(diff, diff);
    if (distSq >= t->radiusSq)
      continue;

    float env = t->cachedEnvelope;
    if (t->legacyHasFlow)
    {
      out->airflowVelocity = MotionVec_Add(
          out->airflowVelocity,
          MotionVec_Scale(MotionFlow_Evaluate(&d->flow, p, d->center,
                                              d->flowAxis, d->radius, s_time,
                                              MOTION_FLOW_SPHERE),
                          env));
    }
    if (d->airflow.strength != 0.0f)
    {
      out->airflowVelocity = MotionVec_Add(
          out->airflowVelocity,
          MotionVec_Scale(
              Wind_EvaluateVorticleVelocity(&t->cachedVorticle, p, s_time),
              env));
    }
    if (d->field.layerCount > 0)
    {
      float dist = sqrtf(distSq);
      float w = 1.0f - dist * t->invRadius;
      w = w * w * (3.0f - 2.0f * w) * env;
      out->forceNewtons = MotionVec_Add(
          out->forceNewtons,
          MotionVec_Scale(ForceField_Evaluate(&d->field, p, v, s_time,
                                              d->center, (Vector3){0, 1, 0}),
                          w));
    }
  }
}

bool MotionFields_GetArrival(MotionFieldHandle h, MotionArrivalProfile *out)
{
  MotionGuideRuntime *g = Motion_FindGuide(h);
  if (!g || !out)
    return false;
  *out = g->desc.arrival;
  return true;
}

bool MotionFields_GetPathTransport(MotionFieldHandle h,
                                   MotionPathTransportSnapshot *out)
{
  if (!out)
    return false;
  *out = (MotionPathTransportSnapshot){0};
  const MotionTargetRuntime *target = Motion_FindTarget(h);
  if (!target || !target->typed ||
      target->physical.volume.shape != FIELD_PATH_TUBE)
    return false;
  out->path = &target->physical.volume.path;
  out->transform = target->transportFrame;
  out->field = &target->physical;
  out->ageSec = target->age;
  return true;
}

static void Motion_AddGuideLayers(MotionGuideRuntime *g, Vector3 p, Vector3 v,
                                  const MotionReceiver *r, float effectiveWeight,
                                  const MotionPathSample *cachedSample,
                                  MotionFieldSample *out)
{
  int layerCount = g->desc.field.layerCount;
  if (layerCount <= 0 || r->arrived || effectiveWeight <= 0.0f)
    return;
  MotionPathSample f =
      cachedSample ? *cachedSample
                   : MotionPath_Sample(&g->desc.path, r->distance);
  ForceField field;
  field.layerCount = layerCount;
  for (int j = 0; j < layerCount; ++j)
  {
    field.layers[j] = g->desc.field.layers[j];
    field.layers[j].origin = MotionVec_Add(
        f.position, MotionPath_WorldOffset(f, field.layers[j].origin));
    field.layers[j].direction =
        MotionPath_WorldOffset(f, field.layers[j].direction);
  }
  out->forceNewtons = MotionVec_Add(
      out->forceNewtons,
      MotionVec_Scale(
          ForceField_Evaluate(&field, p, v, s_time, f.position, f.tangent),
          effectiveWeight));
}

static void Motion_SampleAnchoredLegacy(Vector3 p, Vector3 v, float massKg,
                                        float dt, unsigned int mask,
                                        MotionFieldSample *out)
{
  if (!out)
    return;
  *out = (MotionFieldSample){0};
  if (s_activeGuideCount == 0 && s_activeLegacyTargetCount == 0)
    return;
  if (!Motion_FiniteVector(p) || !Motion_FiniteVector(v) ||
      !isfinite(massKg) || massKg <= 0 || !isfinite(dt) || dt < 0)
    return;
  for (int idx = 0; idx < s_activeGuideCount; ++idx)
  {
    MotionGuideRuntime *g = &s_guides[s_activeGuides[idx]];
    MotionPathSample f;
    if (g->cachedEnvelope <= 0.0f || !(g->desc.receiverMask & mask) ||
        !Motion_InGuide(g, p, &f))
      continue;
    MotionReceiver r = {
        .guide = g->handle, .distance = f.distance, .segment = f.segment};
    float effWeight = 0.0f;
    MotionPathSample layerSample;
    out->forceNewtons = MotionVec_Add(
        out->forceNewtons,
        Motion_GuideForceEx(g, p, v, massKg, dt, &r, &f, &effWeight,
                            &layerSample));
    out->captured = true;
    Motion_AddGuideLayers(g, p, v, &r, effWeight, &layerSample, out);
  }
  Motion_SampleTargets(p, v, mask, out);
}

static void Motion_ExpandBounds(Vector3 p, float radius, Vector3 *lo,
                                Vector3 *hi)
{
  lo->x = fminf(lo->x, p.x - radius);
  lo->y = fminf(lo->y, p.y - radius);
  lo->z = fminf(lo->z, p.z - radius);
  hi->x = fmaxf(hi->x, p.x + radius);
  hi->y = fmaxf(hi->y, p.y + radius);
  hi->z = fmaxf(hi->z, p.z + radius);
}

bool MotionFields_GetAnchoredBounds(unsigned int mask, Vector3 *lo,
                                    Vector3 *hi)
{
  if (!lo || !hi)
    return false;
  *lo = (Vector3){FLT_MAX, FLT_MAX, FLT_MAX};
  *hi = (Vector3){-FLT_MAX, -FLT_MAX, -FLT_MAX};
  bool found = false;
  for (int idx = 0; idx < s_activeGuideCount; ++idx)
  {
    MotionGuideRuntime *g = &s_guides[s_activeGuides[idx]];
    if (!(g->desc.receiverMask & mask))
      continue;
    lo->x = fminf(lo->x, g->guideBoundsMin.x);
    lo->y = fminf(lo->y, g->guideBoundsMin.y);
    lo->z = fminf(lo->z, g->guideBoundsMin.z);
    hi->x = fmaxf(hi->x, g->guideBoundsMax.x);
    hi->y = fmaxf(hi->y, g->guideBoundsMax.y);
    hi->z = fmaxf(hi->z, g->guideBoundsMax.z);
    found = true;
  }
  for (int idx = 0; idx < s_activeTargetCount; ++idx)
  {
    MotionTargetRuntime *t = &s_targets[s_activeTargets[idx]];
    if (!t->typed && (t->desc.receiverMask & mask))
    {
      Motion_ExpandBounds(t->desc.center, t->desc.radius, lo, hi);
      found = true;
    }
    FieldDesc *d = t->typed                   ? &t->physical
                   : t->desc.usePhysicalField ? &t->desc.physicalField
                                              : NULL;
    if (d && (t->extKind != MOTION_EXT_WAKE || t->ext.wake.count > 0) && ((d->receiverMask ? d->receiverMask
                               : MOTION_RECEIVER_ALL_COMPONENTS) &
              mask))
    {
      lo->x = fminf(lo->x, t->physicalBoundsMin.x);
      lo->y = fminf(lo->y, t->physicalBoundsMin.y);
      lo->z = fminf(lo->z, t->physicalBoundsMin.z);
      hi->x = fmaxf(hi->x, t->physicalBoundsMax.x);
      hi->y = fmaxf(hi->y, t->physicalBoundsMax.y);
      hi->z = fmaxf(hi->z, t->physicalBoundsMax.z);
      found = true;
    }
  }
  if (!found)
    *lo = *hi = (Vector3){0};
  return found;
}

static void Motion_SampleLegacy(Vector3 p, Vector3 v, float massKg, float dt,
                                unsigned int mask, MotionReceiver *r,
                                MotionFieldSample *out)
{
  if (!out)
    return;
  *out = (MotionFieldSample){0};
  if (s_activeGuideCount == 0 && s_activeLegacyTargetCount == 0)
  {
    if (r && r->guide)
      MotionReceiver_ClearGuide(r);
    return;
  }
  if (!isfinite(massKg) || massKg <= 0 || !isfinite(dt) || dt < 0)
    return;
  MotionReceiver local = {0};
  if (!r)
    r = &local;

  MotionGuideRuntime *bound = Motion_FindGuide(r->guide);
  MotionPathSample cachedProj = {0};
  bool hasCachedProj = false;

  if (!bound || !(bound->desc.receiverMask & mask) ||
      (r->arrived && (bound->desc.arrival.mode == MOTION_ARRIVAL_RELEASE ||
                      bound->desc.arrival.mode == MOTION_ARRIVAL_DESTROY)))
  {
    MotionReceiver_ClearGuide(r);
    bound = NULL;
  }

  if (bound && !r->arrived)
  {
    if (bound->desc.formation == MOTION_FORMATION_SHELL)
    {
      Vector3 diff = MotionVec_Sub(p, bound->headSample.position);
      if (MotionVec_Dot(diff, diff) > bound->headRadius * bound->headRadius)
      {
        MotionReceiver_ClearGuide(r);
        bound = NULL;
      }
      else
      {
        cachedProj = bound->headSample;
        hasCachedProj = true;
      }
    }
    else
    {
      cachedProj =
          MotionPath_Project(&bound->desc.path, p, r->segment, r->segment + 2);
      hasCachedProj = true;
      float rad = Motion_GuideRadiusFast(&bound->desc, bound->invPathLength,
                                         cachedProj.distance);
      Vector3 diff = MotionVec_Sub(p, cachedProj.position);
      if (MotionVec_Dot(diff, diff) > rad * rad)
      {
        MotionReceiver_ClearGuide(r);
        bound = NULL;
        hasCachedProj = false;
      }
      else if (bound->desc.mode == MOTION_GUIDE_PULSE)
      {
        float centre =
            Motion_Clamp(bound->distance, 0.0f, bound->desc.path.length);
        if (!Motion_InGuideBounds(bound, p) ||
            fabsf(cachedProj.distance - centre) >
                fmaxf(bound->desc.pulseLength, 0.01f) * 0.5f)
        {
          MotionReceiver_ClearGuide(r);
          bound = NULL;
          hasCachedProj = false;
        }
      }
    }
  }

  if (!bound)
  {
    for (int idx = 0; idx < s_activeGuideCount; idx++)
    {
      MotionGuideRuntime *g = &s_guides[s_activeGuides[idx]];
      MotionPathSample f;
      if ((g->desc.receiverMask & mask) && Motion_InGuide(g, p, &f))
      {
        MotionFields_CaptureWithSample(g, p, &f, r);
        bound = g;
        cachedProj = f;
        hasCachedProj = true;
        break;
      }
    }
  }

  if (bound)
  {
    float effWeight = 0.0f;
    MotionPathSample layerSample;
    out->forceNewtons = Motion_GuideForceEx(
        bound, p, v, massKg, dt, r, hasCachedProj ? &cachedProj : NULL,
        &effWeight, &layerSample);
    out->captured = !r->arrived;
    Motion_AddGuideLayers(bound, p, v, r, effWeight, &layerSample, out);
  }
  Motion_SampleTargets(p, v, mask, out);
}

MotionArrivalMode MotionFields_AdvanceReceiver(MotionReceiver *r,
                                               Vector3 before, Vector3 after,
                                               Vector3 velocity)
{
  if (!r || r->arrived || !Motion_FiniteVector(before) ||
      !Motion_FiniteVector(after) || !Motion_FiniteVector(velocity))
    return MOTION_ARRIVAL_RELEASE;
  MotionGuideRuntime *g = Motion_FindGuide(r->guide);
  if (!g)
    return MOTION_ARRIVAL_RELEASE;
  MotionPathSample f = g->endSample;
  Vector3 goal = MotionVec_Add(
      f.position,
      Motion_RotateLane(f, r->localOffset, &g->desc.flow, g->endRadius,
                        r->flowTime));
  if (Motion_SegmentDistance(before, after, goal) >
      fmaxf(g->desc.arrival.radius, 0.01f))
    return MOTION_ARRIVAL_RELEASE;
  if (g->desc.formation == MOTION_FORMATION_STREAM &&
      r->distance < g->desc.path.length - fmaxf(g->desc.radius * 0.75f,
                                                g->desc.arrival.radius * 2))
    return MOTION_ARRIVAL_RELEASE;
  if (g->desc.formation == MOTION_FORMATION_SHELL &&
      g->distance < g->desc.path.length - g->desc.arrival.radius)
    return MOTION_ARRIVAL_RELEASE;

  r->localOffset = MotionPath_LocalOffset(f, MotionVec_Sub(goal, f.position));
  r->flowTime = 0;
  r->arrived = true;

  MotionArrivalMode action = g->desc.arrival.mode;

  if (!g->fired)
  {
    g->fired = true;
    Motion_Trace("arrival", g->handle, (int)action);
    for (int i = 0;
         i < g->desc.arrival.targetCount && i < MOTION_ARRIVAL_MAX_TARGETS;
         i++)
    {
      MotionTargetDesc d = g->desc.arrival.targets[i];
      d.center = MotionVec_Add(d.center, f.position);
      if (d.usePhysicalField)
        d.physicalField.transform.position =
            MotionVec_Add(d.physicalField.transform.position, f.position);
      for (int j = 0; j < d.field.layerCount && j < FORCE_FIELD_MAX_LAYERS; j++)
        d.field.layers[j].origin =
            MotionVec_Add(d.field.layers[j].origin, f.position);
      if (!MotionFields_CreateTarget(&d))
        Motion_Trace("target_rejected", g->handle, i);
    }
    if (g->desc.arrival.callback)
    {
      MotionArrivalEvent event = {g->handle, f.position, after, velocity};
      g->desc.arrival.callback(&event, g->desc.arrival.userData);
    }
  }
  return action;
}

FieldDesc MotionField_Default(void)
{
  FieldDesc d = {0};
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = 1;
  d.transform = FieldTransform_Identity();
  d.lifetime.durationSec = 2;
  d.receiverMask = MOTION_RECEIVER_ALL_COMPONENTS;
  d.flow.axis = (Vector3){0, 1, 0};
  return d;
}

static bool Motion_ValidPhysical(const FieldDesc *d)
{
  if (!d || d->forceLawCount < 0 || d->forceLawCount > FIELD_MAX_FORCE_LAWS ||
      d->volume.shape < FIELD_SPHERE || d->volume.shape > FIELD_PATH_TUBE ||
      !isfinite(d->lifetime.durationSec) || d->lifetime.durationSec <= 0 ||
      !isfinite(d->lifetime.startDelaySec) || d->lifetime.startDelaySec < 0 ||
      !isfinite(d->lifetime.startDelaySec + d->lifetime.durationSec) ||
      !isfinite(d->lifetime.attackSec) || d->lifetime.attackSec < 0 ||
      !isfinite(d->lifetime.fadeSec) || d->lifetime.fadeSec < 0 ||
      !isfinite(d->volume.coreFraction) || d->volume.coreFraction < 0 ||
      d->volume.coreFraction >= 1 || !MotionFlow_IsValid(&d->flow.procedural) ||
      !Motion_FiniteVector(d->volume.capsuleStart) ||
      !Motion_FiniteVector(d->volume.capsuleEnd) ||
      !Motion_FiniteVector(d->transform.axisX) ||
      !Motion_FiniteVector(d->transform.axisY) ||
      !Motion_FiniteVector(d->transform.axisZ) ||
      !Motion_FiniteVector(d->transform.position) ||
      !Motion_FiniteVector(d->transform.frameVelocityMps) ||
      !Motion_FiniteVector(d->transform.angularVelocityRadPerSec))
    return false;
  const FieldTransform *t = &d->transform;
  if (fabsf(MotionVec_Length(t->axisX) - 1) > 0.001f ||
      fabsf(MotionVec_Length(t->axisY) - 1) > 0.001f ||
      fabsf(MotionVec_Length(t->axisZ) - 1) > 0.001f ||
      fabsf(MotionVec_Dot(t->axisX, t->axisY)) > 0.001f ||
      MotionVec_Dot(MotionVec_Cross(t->axisX, t->axisY), t->axisZ) < 0.999f)
    return false;
  if (d->volume.shape == FIELD_BOX)
  {
    if (!Motion_FiniteVector(d->volume.halfExtentsM) ||
        d->volume.halfExtentsM.x <= 0 || d->volume.halfExtentsM.y <= 0 ||
        d->volume.halfExtentsM.z <= 0)
      return false;
  }
  else if (!isfinite(d->volume.radiusM) || d->volume.radiusM <= 0)
    return false;
  MotionPath checked;
  if (d->volume.shape == FIELD_PATH_TUBE &&
      !MotionPath_Build(&checked, d->volume.path.points, d->volume.path.count))
    return false;
  if (d->trajectory.mode < FIELD_TRAJECTORY_STATIC ||
      d->trajectory.mode > FIELD_TRAJECTORY_PATH)
    return false;
  if (d->trajectory.mode == FIELD_TRAJECTORY_PATH &&
      (!isfinite(d->trajectory.speedMps) || d->trajectory.speedMps < 0 ||
       !MotionPath_Build(&checked, d->trajectory.path.points,
                         d->trajectory.path.count)))
    return false;
  for (int i = 0; i < d->forceLawCount; ++i)
  {
    const ForceLaw *l = &d->forceLaws[i];
    if (l->type < FORCE_LAW_NEWTONS || l->type > FORCE_LAW_CURL_FORCE ||
        !Motion_FiniteVector(l->forceNewtons) ||
        !Motion_FiniteVector(l->accelerationMps2) ||
        !Motion_FiniteVector(l->center) || !isfinite(l->magnitudeNewtons) ||
        !isfinite(l->springStiffnessNPerM) || l->springStiffnessNPerM < 0 ||
        !isfinite(l->dampingNsPerM) || l->dampingNsPerM < 0 ||
        !isfinite(l->forwardForceNewtons) || l->forwardForceNewtons < 0)
      return false;
    if (l->type == FORCE_LAW_CURL_FORCE &&
        (l->magnitudeNewtons < 0 || !MotionFlow_IsValid(&l->procedural)))
      return false;
    if (l->type == FORCE_LAW_MOVING_GUIDE &&
        (d->volume.shape != FIELD_SPHERE || l->magnitudeNewtons < 0))
      return false;
    if (l->type == FORCE_LAW_PATH_GUIDE &&
        (d->volume.shape != FIELD_PATH_TUBE || l->magnitudeNewtons < 0))
      return false;
  }
  return isfinite(d->flow.followSpeedMps) &&
         Motion_FiniteVector(d->flow.velocityMps) &&
         Motion_FiniteVector(d->flow.axis) && isfinite(d->flow.blendWeight) &&
         d->flow.blendWeight >= 0;
}

MotionFieldHandle MotionFields_CreateField(const FieldDesc *d)
{
  if (!Motion_ValidPhysical(d))
    return MOTION_FIELD_INVALID;
  for (int i = 0; i < MOTION_FIELDS_MAX_TARGETS; ++i)
    if (!s_targets[i].handle)
    {
      MotionTargetRuntime *t = &s_targets[i];
      *t = (MotionTargetRuntime){
          .physical = *d,
          .typed = true,
          .handle = Motion_NewHandle(MOTION_FIELDS_MAX_GUIDES + i)};
      if (!t->physical.receiverMask)
        t->physical.receiverMask = MOTION_RECEIVER_ALL_COMPONENTS;
      Motion_CanonicalizePhysicalPaths(&t->physical);
      Motion_CachePhysicalTarget(t);
      Motion_RebuildActiveLists();
      return t->handle;
    }
  return MOTION_FIELD_INVALID;
}

bool MotionFields_SetTransform(MotionFieldHandle handle,
                               const FieldTransform *transform)
{
  MotionTargetRuntime *target = Motion_FindTarget(handle);
  if (!target || !target->typed || !transform || target->extKind == MOTION_EXT_WAKE || target->extKind == MOTION_EXT_TERRAIN)
    return false;
  FieldDesc candidate = target->physical;
  candidate.transform = *transform;
  if (!Motion_ValidPhysical(&candidate))
    return false;
  target->frame = 0;
  target->frameRevision = 0;
  target->physical.transform = *transform;
  Motion_CachePhysicalTarget(target);
  Motion_RebuildBroadphase();
  return true;
}

bool MotionFields_BindFrame(MotionFieldHandle handle, MotionFrameHandle frame,
                            const FieldTransform *localFrame)
{
  MotionTargetRuntime *target = Motion_FindTarget(handle);
  if (!target || !target->typed || target->extKind == MOTION_EXT_WAKE || target->extKind == MOTION_EXT_TERRAIN)
    return false;
  if (!frame)
  {
    target->frame = 0;
    target->frameRevision = 0;
    target->physical.transform.frameVelocityMps = (Vector3){0};
    target->physical.transform.angularVelocityRadPerSec = (Vector3){0};
    Motion_CachePhysicalTarget(target);
    Motion_RebuildBroadphase();
    return true;
  }
  MotionFrameSnapshot snapshot;
  if (!MotionFrame_Snapshot(frame, (Vector3){0}, &snapshot) ||
      !MotionFrame_IsRigidTransform(&snapshot.transform))
    return false;
  FieldTransform local =
      localFrame ? *localFrame
                 : (FieldTransform){
                       .axisX = {1, 0, 0}, .axisY = {0, 1, 0}, .axisZ = {0, 0, 1}};
  FieldDesc candidate = target->physical;
  candidate.transform = local;
  if (!Motion_ValidPhysical(&candidate))
    return false;
  candidate.transform = Motion_ComposeFrame(&snapshot.transform, &local);
  if (!Motion_ValidPhysical(&candidate))
    return false;
  target->localFrame = local;
  target->frame = frame;
  target->frameRevision = 0;
  Motion_UpdateBoundFrame(target);
  Motion_CachePhysicalTarget(target);
  Motion_RebuildBroadphase();
  return true;
}

MotionFieldHandle MotionFields_SpawnStaticAttractor(Vector3 center,
                                                    float radiusM,
                                                    float pullStrengthN,
                                                    float durationSec,
                                                    float attackSec,
                                                    float fadeSec)
{
  if (!Motion_FiniteVector(center) || radiusM <= 0.0f || durationSec <= 0.0f)
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = radiusM;
  d.volume.coreFraction = 0.2f;
  d.transform.position = center;
  d.lifetime.durationSec = durationSec;
  d.lifetime.attackSec = fmaxf(attackSec, 0.0f);
  d.lifetime.fadeSec = fmaxf(fadeSec, 0.0f);
  d.receiverMask = MOTION_RECEIVER_ALL;
  if (pullStrengthN != 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_RADIAL_ATTRACTION,
                   .center = (Vector3){0, 0, 0},
                   .magnitudeNewtons = pullStrengthN};
  }
  return MotionFields_CreateField(&d);
}

MotionFieldHandle MotionFields_SpawnMovingGuide(const MotionPath *path,
                                                float speedMps, float radiusM,
                                                float pullStrengthN,
                                                float swirlSpeedMps,
                                                float turbulenceSpeedMps,
                                                float durationSec)
{
  if (!path || path->count < 2 || speedMps < 0.0f || radiusM <= 0.0f ||
      durationSec <= 0.0f)
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = radiusM;
  d.volume.coreFraction = 0.25f;
  d.trajectory.mode = FIELD_TRAJECTORY_PATH;
  d.trajectory.path = *path;
  d.trajectory.speedMps = speedMps;
  d.lifetime.durationSec = durationSec;
  d.lifetime.attackSec = 0.2f;
  d.lifetime.fadeSec = 0.3f;
  d.receiverMask = MOTION_RECEIVER_ALL;

  if (pullStrengthN != 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_RADIAL_ATTRACTION,
                   .center = (Vector3){0, 0, 0},
                   .magnitudeNewtons = pullStrengthN};
  }
  if (speedMps > 0.0f || swirlSpeedMps != 0.0f || turbulenceSpeedMps > 0.0f)
  {
    d.flow.enabled = true;
    d.flow.addBackgroundVelocity = true;
    d.flow.axis = MotionPath_Sample(path, 0).tangent;
    d.flow.procedural.swirlSpeedMps = swirlSpeedMps;
    d.flow.procedural.turbulenceSpeedMps = turbulenceSpeedMps;
    d.flow.procedural.eddyLengthM = radiusM * 0.3f;
    d.flow.blendWeight = 1.0f;
  }
  return MotionFields_CreateField(&d);
}

MotionFieldHandle MotionFields_SpawnStaticVortex(Vector3 center, Vector3 axis,
                                                 float radiusM,
                                                 float swirlSpeedMps,
                                                 float inwardPullN,
                                                 float durationSec,
                                                 float attackSec,
                                                 float fadeSec)
{
  if (!Motion_FiniteVector(center) || radiusM <= 0.0f || durationSec <= 0.0f)
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = radiusM;
  d.volume.coreFraction = 0.15f;
  d.transform.position = center;
  d.lifetime.durationSec = durationSec;
  d.lifetime.attackSec = fmaxf(attackSec, 0.0f);
  d.lifetime.fadeSec = fmaxf(fadeSec, 0.0f);
  d.receiverMask = MOTION_RECEIVER_ALL;

  if (inwardPullN != 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_RADIAL_ATTRACTION,
                   .center = (Vector3){0, 0, 0},
                   .magnitudeNewtons = inwardPullN};
  }
  if (swirlSpeedMps != 0.0f)
  {
    d.flow.enabled = true;
    d.flow.axis = Field_NormalizeAxisOrUp(axis);
    d.flow.procedural.swirlSpeedMps = swirlSpeedMps;
    d.flow.procedural.eddyLengthM = radiusM * 0.25f;
    d.flow.blendWeight = 1.0f;
  }
  return MotionFields_CreateField(&d);
}

MotionFieldHandle MotionFields_SpawnMovingTornado(const MotionPath *path,
                                                  float travelSpeedMps,
                                                  float radiusM,
                                                  float pullStrengthN,
                                                  float swirlSpeedMps,
                                                  float updraftMps,
                                                  float durationSec)
{
  if (!path || path->count < 2 || travelSpeedMps < 0.0f || radiusM <= 0.0f ||
      durationSec <= 0.0f)
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = radiusM;
  d.volume.coreFraction = 0.25f;
  d.trajectory.mode = FIELD_TRAJECTORY_PATH;
  d.trajectory.path = *path;
  d.trajectory.speedMps = travelSpeedMps;
  d.lifetime.durationSec = durationSec;
  d.lifetime.attackSec = 0.15f;
  d.lifetime.fadeSec = fminf(0.55f, durationSec * 0.35f);
  d.receiverMask = MOTION_RECEIVER_ALL;
  d.preserveSphereOffsets = true;

  float pull = pullStrengthN > 0.0f ? pullStrengthN : 1.5f;
  d.forceLaws[d.forceLawCount++] =
      (ForceLaw){.type = FORCE_LAW_MOVING_GUIDE,
                 .center = (Vector3){0, 0, 0},
                 .magnitudeNewtons = pull,
                 .springStiffnessNPerM = pull / radiusM};

  d.flow.enabled = true;
  d.flow.addBackgroundVelocity = true;
  d.flow.axis = (Vector3){0.0f, 1.0f, 0.0f}; /* Vertical tornado axis, not path tangent */
  d.flow.velocityMps = (Vector3){0.0f, updraftMps, 0.0f};
  d.flow.procedural.swirlSpeedMps = swirlSpeedMps;
  d.flow.procedural.eddyLengthM = radiusM * 0.28f;
  d.flow.blendWeight = 1.0f;
  return MotionFields_CreateField(&d);
}

MotionFieldHandle MotionFields_SpawnTornadoColumn(Vector3 origin, const MotionPath *path,
                                                  float travelSpeedMps, float radiusM,
                                                  float heightM, float inwardPullN,
                                                  float swirlSpeedMps, float updraftMps,
                                                  float turbulenceSpeedMps, float durationSec)
{
  if (!Motion_FiniteVector(origin) || radiusM <= 0.0f || heightM <= 0.05f ||
      travelSpeedMps < 0.0f || durationSec <= 0.0f)
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_CAPSULE;
  d.volume.capsuleStart = (Vector3){0.0f, 0.0f, 0.0f};
  d.volume.capsuleEnd = (Vector3){0.0f, heightM, 0.0f};
  d.volume.radiusM = radiusM;
  d.volume.coreFraction = 0.22f;
  d.transform.position = origin;
  if (path && path->count >= 2 && travelSpeedMps > 0.0f)
  {
    d.trajectory.mode = FIELD_TRAJECTORY_PATH;
    d.trajectory.path = *path;
    d.trajectory.speedMps = travelSpeedMps;
    d.transform.position = (Vector3){0.0f, 0.0f, 0.0f};
  }
  d.lifetime.durationSec = durationSec;
  d.lifetime.attackSec = fminf(0.14f, durationSec * 0.25f);
  d.lifetime.fadeSec = fminf(0.35f, durationSec * 0.30f);
  d.receiverMask = MOTION_RECEIVER_ALL_COMPONENTS;

  if (inwardPullN != 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_RADIAL_ATTRACTION,
                   .center = (Vector3){0.0f, heightM * 0.35f, 0.0f},
                   .magnitudeNewtons = inwardPullN};
  }
  if (turbulenceSpeedMps > 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_CURL_FORCE,
                   .magnitudeNewtons = fmaxf(fabsf(inwardPullN) * 0.45f, 1.5f),
                   .procedural = {.turbulenceSpeedMps = turbulenceSpeedMps,
                                  .swirlSpeedMps = 0.0f,
                                  .eddyLengthM = radiusM * 0.35f}};
  }

  d.flow.enabled = true;
  d.flow.addBackgroundVelocity = true;
  d.flow.axis = (Vector3){0.0f, 1.0f, 0.0f};
  d.flow.velocityMps = (Vector3){0.0f, updraftMps, 0.0f};
  d.flow.procedural.swirlSpeedMps = swirlSpeedMps;
  d.flow.procedural.turbulenceSpeedMps = fmaxf(turbulenceSpeedMps, 0.0f);
  d.flow.procedural.eddyLengthM = radiusM * 0.35f;
  d.flow.blendWeight = 1.0f;
  return MotionFields_CreateField(&d);
}

MotionFieldHandle MotionFields_SpawnRadialBurst(Vector3 center, float radiusM,
                                                float outwardForceN, float upwardAccelMps2,
                                                float turbulenceSpeedMps, float durationSec,
                                                float attackSec, float fadeSec)
{
  if (!Motion_FiniteVector(center) || radiusM <= 0.0f || durationSec <= 0.0f)
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = radiusM;
  d.volume.coreFraction = 0.18f;
  d.transform.position = center;
  d.lifetime.durationSec = durationSec;
  d.lifetime.attackSec = fmaxf(attackSec, 0.0f);
  d.lifetime.fadeSec = fmaxf(fadeSec, 0.0f);
  d.receiverMask = MOTION_RECEIVER_ALL_COMPONENTS;

  if (outwardForceN != 0.0f)
  {
    /* Negative magnitude in FORCE_LAW_RADIAL_ATTRACTION pushes radially outward from center. */
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_RADIAL_ATTRACTION,
                   .center = (Vector3){0.0f, 0.0f, 0.0f},
                   .magnitudeNewtons = -fabsf(outwardForceN)};
  }
  if (upwardAccelMps2 != 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_ACCELERATION,
                   .accelerationMps2 = (Vector3){0.0f, upwardAccelMps2, 0.0f}};
  }
  if (turbulenceSpeedMps > 0.0f)
  {
    d.forceLaws[d.forceLawCount++] =
        (ForceLaw){.type = FORCE_LAW_CURL_FORCE,
                   .magnitudeNewtons = fmaxf(fabsf(outwardForceN) * 0.35f, 1.2f),
                   .procedural = {.turbulenceSpeedMps = turbulenceSpeedMps,
                                  .swirlSpeedMps = 0.0f,
                                  .eddyLengthM = radiusM * 0.32f}};
  }
  if (turbulenceSpeedMps > 0.0f || upwardAccelMps2 > 0.0f)
  {
    d.flow.enabled = true;
    d.flow.addBackgroundVelocity = true;
    d.flow.axis = (Vector3){0.0f, 1.0f, 0.0f};
    d.flow.velocityMps = (Vector3){0.0f, fmaxf(upwardAccelMps2 * 0.35f, 0.0f), 0.0f};
    d.flow.procedural.turbulenceSpeedMps = fmaxf(turbulenceSpeedMps, 0.0f);
    d.flow.procedural.eddyLengthM = radiusM * 0.32f;
    d.flow.blendWeight = 1.0f;
  }
  return MotionFields_CreateField(&d);
}

/* Expanding spherical force shell; GPU extension uses reserved lanes. */
MotionFieldHandle MotionFields_SpawnPressureWave(Vector3 center,
    float speedMps, float halfWidthM, float peakForceN, float decayDistanceM,
    float durationSec, float attackSec, float fadeSec, unsigned int mask)
{
  if (!Motion_FiniteVector(center) || !isfinite(speedMps) || speedMps <= 0 ||
      !isfinite(halfWidthM) || halfWidthM <= 0 ||
      !isfinite(peakForceN) || !isfinite(decayDistanceM) || decayDistanceM < 0 ||
      !isfinite(durationSec) || durationSec <= 0 ||
      !isfinite(attackSec) || attackSec < 0 || !isfinite(fadeSec) || fadeSec < 0)
    return MOTION_FIELD_INVALID;
  float radius = speedMps * durationSec + halfWidthM;
  if (!isfinite(radius) || radius <= 0 || !isfinite(radius*radius))
    return MOTION_FIELD_INVALID;
  FieldDesc d = MotionField_Default();
  d.volume.shape = FIELD_SPHERE;
  d.volume.radiusM = radius;
  d.volume.coreFraction = 0.0f;
  d.transform.position = center;
  d.lifetime = (FieldLifetime){.durationSec=durationSec,.attackSec=attackSec,.fadeSec=fadeSec};
  d.receiverMask = mask;
  d.forceLawCount = 1;
  d.forceLaws[0] = (ForceLaw){.type=FORCE_LAW_RADIAL_ATTRACTION,
                              .magnitudeNewtons=-peakForceN};
  MotionFieldHandle handle = MotionFields_CreateField(&d);
  MotionTargetRuntime *t = Motion_FindTarget(handle);
  if (t) {
    t->pressureWave = true;
    t->waveSpeed = speedMps;
    t->waveHalfWidth = halfWidthM;
    t->waveDecayDistance = decayDistanceM;
    ++s_gpuSceneEpoch;
  }
  return handle;
}


/* Extended analytic fields intentionally use a zero Newton placeholder in the
 * ordinary descriptor: old shaders fail closed, and all lifecycle/bounds/mask
 * machinery stays shared. The dedicated evaluator supplies the real response. */
static bool Motion_ExtLifetime(float duration,float attack,float fade)
{
  return isfinite(duration) && duration>0 && isfinite(attack) && attack>=0 &&
         isfinite(fade) && fade>=0;
}
static bool Motion_ExtRadius(float r)
{
  return isfinite(r) && r>1e-5f && isfinite(r*r);
}
static MotionTargetRuntime *Motion_CreateExtended(Vector3 center,Vector3 axis,
    float radius,float duration,float attack,float fade,unsigned int mask)
{
  if (!Motion_FiniteVector(center) || !Motion_ExtRadius(radius) ||
      !Motion_ExtLifetime(duration,attack,fade)) return NULL;
  FieldDesc d=MotionField_Default();
  d.transform.position=center; d.volume.radiusM=radius;
  d.lifetime=(FieldLifetime){.durationSec=duration,.attackSec=attack,.fadeSec=fade};
  d.receiverMask=mask; d.flow.axis=axis;
  d.forceLawCount=1; d.forceLaws[0].type=FORCE_LAW_NEWTONS;
  return Motion_FindTarget(MotionFields_CreateField(&d));
}
MotionFieldHandle MotionFields_SpawnToroidalFlow(const MotionToroidalDesc *d)
{
  if (!d || !Motion_FiniteVector(d->axis) || !Motion_ExtRadius(d->majorRadiusM) ||
      !Motion_ExtRadius(d->tubeRadiusM) || d->majorRadiusM<=d->tubeRadiusM ||
      !isfinite(d->circulationMps) || !isfinite(d->swirlMps) ||
      !isfinite(d->travelSpeedMps) || !isfinite(d->expansionMps) || d->expansionMps<0 ||
      d->priority < -16777215 || d->priority > 16777215) return MOTION_FIELD_INVALID;
  Vector3 axis=MotionVec_Normalize(d->axis);
  if (MotionVec_Dot(axis,axis)<0.5f) return MOTION_FIELD_INVALID;
  float radius=d->majorRadiusM+d->tubeRadiusM+(fabsf(d->travelSpeedMps)+d->expansionMps)*d->durationSec;
  MotionTargetRuntime *t=Motion_CreateExtended(d->center,axis,radius,d->durationSec,d->attackSec,d->fadeSec,d->receiverMask);
  if (!t) return MOTION_FIELD_INVALID;
  t->extKind=MOTION_EXT_TOROIDAL;t->ext.torus=*d;t->ext.torus.axis=axis;
  ++s_gpuSceneEpoch;
  Motion_PublishWind();
  return t->handle;
}
MotionFieldHandle MotionFields_SpawnDirectionalPressureWave(const MotionDirectionalWaveDesc *d)
{
  if (!d || !Motion_FiniteVector(d->axis) || !Motion_ExtRadius(d->speedMps) ||
      !Motion_ExtRadius(d->halfWidthM) || !Motion_ExtRadius(d->startRadiusM) ||
      !Motion_ExtRadius(d->endRadiusM) || !isfinite(d->peakForceN) ||
      !isfinite(d->decayDistanceM) || d->decayDistanceM<0) return MOTION_FIELD_INVALID;
  Vector3 axis=MotionVec_Normalize(d->axis);
  if (MotionVec_Dot(axis,axis)<0.5f) return MOTION_FIELD_INVALID;
  float radius=d->speedMps*d->durationSec+d->halfWidthM+fmaxf(d->startRadiusM,d->endRadiusM);
  MotionTargetRuntime *t=Motion_CreateExtended(d->origin,axis,radius,d->durationSec,d->attackSec,d->fadeSec,d->receiverMask);
  if (!t) return MOTION_FIELD_INVALID;
  t->extKind=MOTION_EXT_DIRECTIONAL;t->ext.directional=*d;t->ext.directional.axis=axis;
  Motion_RebuildBroadphase();
  Motion_PublishWind();
  return t->handle;
}
MotionFieldHandle MotionFields_SpawnTerrainPressureWave(const MotionTerrainWaveDesc *d,
    MotionTerrainHeightFn fn,void *userData)
{
  if (s_activeTargetCount>=MOTION_FIELDS_MAX_TARGETS || !d || !fn || !Motion_FiniteVector(d->origin) || !Motion_ExtRadius(d->speedMps) ||
      !Motion_ExtRadius(d->halfWidthM) || !Motion_ExtRadius(d->heightBandM) ||
      !isfinite(d->peakForceN) || !isfinite(d->decayDistanceM) || d->decayDistanceM<0 ||
      !isfinite(d->liftRatio) || fabsf(d->liftRatio)>10 ||
      !Motion_ExtLifetime(d->durationSec,d->attackSec,d->fadeSec)) return MOTION_FIELD_INVALID;
  float r=d->speedMps*d->durationSec+d->halfWidthM;
  if (!Motion_ExtRadius(r)) return MOTION_FIELD_INVALID;
  float x0=d->origin.x-r,z0=d->origin.z-r,cell=2*r/15;
  if (!isfinite(x0)||!isfinite(z0)||!isfinite(cell)||cell<=0 ||
      x0+cell==x0 || z0+cell==z0 || !isfinite(x0+15*cell)||!isfinite(z0+15*cell)) return MOTION_FIELD_INVALID;
  float heights[256]={0},minY=FLT_MAX,maxY=-FLT_MAX;
  unsigned char valid[256]={0};int cells=0;
  for(int z=0;z<16;z++) for(int x=0;x<16;x++) {
    int i=z*16+x;float h=0;
    if(fn(x0+x*cell,z0+z*cell,userData,&h) && isfinite(h) && fabsf(h)<1e18f) {
      heights[i]=h;valid[i]=1;minY=fminf(minY,h);maxY=fmaxf(maxY,h);
    }
  }
  for(int z=0;z<15;z++) for(int x=0;x<15;x++) {int i=z*16+x;if(valid[i]&&valid[i+1]&&valid[i+16]&&valid[i+17]) cells++;}
  if(!cells || !isfinite(maxY+d->heightBandM)) return MOTION_FIELD_INVALID;
  MotionTargetRuntime *t=Motion_CreateExtended(d->origin,(Vector3){0,1,0},r,d->durationSec,d->attackSec,d->fadeSec,d->receiverMask);
  if(!t) return MOTION_FIELD_INVALID;
  t->extKind=MOTION_EXT_TERRAIN;t->ext.terrain.desc=*d;
  t->ext.terrain.x0=x0;t->ext.terrain.z0=z0;t->ext.terrain.cell=cell;
  memcpy(t->ext.terrain.heights,heights,sizeof(heights));memcpy(t->ext.terrain.valid,valid,sizeof(valid));
  t->physicalBoundsMin=(Vector3){x0,minY-.05f,z0};
  t->physicalBoundsMax=(Vector3){x0+15*cell,maxY+d->heightBandM,z0+15*cell};
  Motion_RebuildBroadphase();
  Motion_PublishWind();
  return t->handle;
}
MotionFieldHandle MotionFields_SpawnThermalPlume(const MotionThermalPlumeDesc *d)
{
  if(!d || !Motion_FiniteVector(d->axis) || !Motion_ExtRadius(d->heightM) ||
      !Motion_ExtRadius(d->baseRadiusM) || !Motion_ExtRadius(d->topRadiusM) ||
      !isfinite(d->updraftMps) || d->updraftMps<0 || !isfinite(d->entrainmentMps) || d->entrainmentMps<0 ||
      !isfinite(d->swirlMps) || d->priority<-16777215 || d->priority>16777215) return MOTION_FIELD_INVALID;
  Vector3 axis=MotionVec_Normalize(d->axis);if(MotionVec_Dot(axis,axis)<.5f) return MOTION_FIELD_INVALID;
  float r=d->heightM+fmaxf(d->baseRadiusM,d->topRadiusM);
  MotionTargetRuntime *t=Motion_CreateExtended(d->origin,axis,r,d->durationSec,d->attackSec,d->fadeSec,d->receiverMask);
  if(!t) return MOTION_FIELD_INVALID;
  t->extKind=MOTION_EXT_THERMAL;t->ext.thermal=*d;t->ext.thermal.axis=axis;
  ++s_gpuSceneEpoch;
  Motion_PublishWind();
  return t->handle;
}
MotionFieldHandle MotionFields_CreateWake(const MotionWakeDesc *d)
{
  if (!d || !Motion_ExtRadius(d->radiusM) || !Motion_ExtLifetime(d->tailLifetimeSec,0,0) ||
      !Motion_ExtLifetime(d->emissionDurationSec,0,0) || !isfinite(d->velocityScale) ||
      !isfinite(d->swirlMps) || d->priority < -16777215 || d->priority > 16777215)
    return MOTION_FIELD_INVALID;
  MotionTargetRuntime *t=Motion_CreateExtended((Vector3){0},(Vector3){0,1,0},d->radiusM,
      d->emissionDurationSec+d->tailLifetimeSec,0,0,d->receiverMask);
  if (!t) return MOTION_FIELD_INVALID;
  t->extKind=MOTION_EXT_WAKE;t->ext.wake.desc=*d;
  Motion_RebuildBroadphase();
  return t->handle;
}
bool MotionFields_RecordWake(MotionFieldHandle handle,Vector3 pos,Vector3 vel,bool discontinuity)
{
  MotionTargetRuntime *t=Motion_FindTarget(handle);
  if (!t || t->extKind!=MOTION_EXT_WAKE || t->ext.wake.ended ||
      t->age>t->ext.wake.desc.emissionDurationSec || !Motion_FiniteVector(pos) ||
      !Motion_FiniteVector(vel) || !isfinite(MotionVec_Dot(pos,pos)) || !isfinite(MotionVec_Dot(vel,vel))) return false;
  MotionWakePoint *points=t->ext.wake.points;
  int n=t->ext.wake.count;
  if (n && t->age==points[n-1].age && !discontinuity) {
    discontinuity=points[n-1].breakBefore; --n;
  } else if (n>=2 && !discontinuity && !points[n-1].breakBefore &&
             points[n-1].age-points[n-2].age <
                t->ext.wake.desc.tailLifetimeSec/(MOTION_WAKE_MAX_SAMPLES-2)) {
    /* Keep a live head, then commit it once it spans the adaptive cadence.
     * High FPS does not consume the whole history before the tail can fade. */
    --n;
  }
  if (n==MOTION_WAKE_MAX_SAMPLES) {
    memmove(points,points+1,(MOTION_WAKE_MAX_SAMPLES-1)*sizeof(*points)); --n;
  }
  points[n++]=(MotionWakePoint){pos,vel,t->age,discontinuity};
  t->ext.wake.count=n;
  float r=t->ext.wake.desc.radiusM;
  Vector3 lo={FLT_MAX,FLT_MAX,FLT_MAX},hi={-FLT_MAX,-FLT_MAX,-FLT_MAX};
  for(int i=0;i<n;i++) Motion_ExpandBounds(points[i].position,r,&lo,&hi);
  t->physicalBoundsMin=lo;t->physicalBoundsMax=hi;
  Motion_RebuildBroadphase();
  return true;
}
bool MotionFields_EndWake(MotionFieldHandle handle)
{
  MotionTargetRuntime *t=Motion_FindTarget(handle);
  if (!t || t->extKind!=MOTION_EXT_WAKE) return false;
  if (!t->ext.wake.ended) {
    t->ext.wake.ended=true;
    t->physical.lifetime.durationSec=fminf(t->physical.lifetime.durationSec,t->age+t->ext.wake.desc.tailLifetimeSec);
    ++s_gpuSceneEpoch;
  }
  return true;
}
static inline float Motion_ExtSmooth(float x) { x=Motion_Clamp(x,0,1);return x*x*(3-2*x); }
/* Integral average of 1-3*x^2+2*x^3 on an interval on one side of zero.
 * Endpoint moments avoid subtracting nearly equal antiderivatives. */
static inline float Motion_ExtLobeMean(float a,float b)
{
  a=fabsf(a);b=fabsf(b);
  return Motion_Clamp(1-(a*a+a*b+b*b)+.5f*(a+b)*(a*a+b*b),0,1);
}
static float Motion_DirectionalWeight(float age,float dt,float axial,float axialVel,
    const MotionDirectionalWaveDesc *d,float *crossTime,float *crossAge)
{
  *crossTime=0;*crossAge=age;
  if(dt<=0) return age>=0 && age<d->durationSec ?
    1-Motion_ExtSmooth(fabsf(axial-d->speedMps*age)/d->halfWidthM):0;
  float lo=fmaxf(0,-age),hi=fminf(dt,d->durationSec-age);
  if (axialVel>0) lo=fmaxf(lo,-axial/axialVel);
  else if (axialVel<0) hi=fminf(hi,-axial/axialVel);
  else if (axial<0) return 0;
  if (!(hi>lo)) return 0;
  float x=(axial-d->speedMps*age)/d->halfWidthM;
  float rate=(axialVel-d->speedMps)/d->halfWidthM;
  if (!isfinite(x) || !isfinite(rate)) return 0;
  if (fabsf(rate)*dt<1e-6f) {
    if (!(fabsf(x)<1)) return 0;
  } else {
    float a=(-1-x)/rate,b=(1-x)/rate;
    lo=fmaxf(lo,fminf(a,b));hi=fminf(hi,fmaxf(a,b));
    if (!(hi>lo)) return 0;
  }
  float a=Motion_Clamp(x+rate*lo,-1,1),b=Motion_Clamp(x+rate*hi,-1,1);
  float mean;
  if (a*b<0) {float f=fabsf(a)/(fabsf(a)+fabsf(b));mean=f*Motion_ExtLobeMean(a,0)+(1-f)*Motion_ExtLobeMean(0,b);}
  else mean=Motion_ExtLobeMean(a,b);
  *crossTime=lo+(hi-lo)*.5f;*crossAge=age+*crossTime;
  return mean*((hi-lo)/dt);
}
static bool Motion_TerrainSample(const MotionTargetRuntime *t,Vector3 p,float *height,Vector3 *normal)
{
  float cell=t->ext.terrain.cell;
  float x=(p.x-t->ext.terrain.x0)/cell,z=(p.z-t->ext.terrain.z0)/cell;
  if(!(x>=0 && x<=15 && z>=0 && z<=15)) return false;
  int ix=(int)fminf(x,14),iz=(int)fminf(z,14),i=iz*16+ix;
  const unsigned char *valid=t->ext.terrain.valid;const float *h=t->ext.terrain.heights;
  if(!valid[i]||!valid[i+1]||!valid[i+16]||!valid[i+17]) return false;
  float u=x-ix,w=z-iz,a=h[i],b=h[i+1],c=h[i+16],d=h[i+17];
  float ab=a+(b-a)*u,cd=c+(d-c)*u;
  *height=ab+(cd-ab)*w;
  float dx=((b-a)*(1-w)+(d-c)*w)/cell,dz=((c-a)*(1-u)+(d-b)*u)/cell;
  *normal=MotionVec_Normalize((Vector3){-dx,1,-dz});
  return isfinite(*height) && MotionVec_Dot(*normal,*normal)>.5f;
}
/* Ellipsoid-space segment distance gives an inexpensive soft shadow. The
 * nearest normal removes only inward velocity/force, not outward/tangential
 * components. Pressure shadow uses the source-to-receiver segment; flows
 * only use local deflection. No ambient wind or unrelated field is modified. */
static Vector3 Motion_ObstacleLocal(Vector3 p, Vector3 center, Vector3 inv) {
  return (Vector3){(p.x-center.x)*inv.x,(p.y-center.y)*inv.y,(p.z-center.z)*inv.z};
}
static float Motion_ObstacleSmooth(float x) {
  x=Motion_Clamp(x,0,1); return x*x*(3-2*x);
}
static Vector3 Motion_ObstacleFilter(const MotionTargetRuntime *t, Vector3 source,
                                     Vector3 p, Vector3 value, bool pressure,
                                     bool *inside) {
  *inside=false;
  if (!t->obstacleCount) return value;
  const MotionObstacleResponse c=t->obstacleResponse;
  float transmission=1;
  for (int i=0;i<t->obstacleCount;i++) {
    Vector3 center=t->obstacles[i].center,inv=t->obstacles[i].radii;
    Vector3 b=Motion_ObstacleLocal(p,center,inv);
    float b2=MotionVec_Dot(b,b);
    if (!(b2>=0) || !isfinite(b2)) continue;
    if (b2<1) { *inside=true; return (Vector3){0}; }
    float limit=1+c.skinFraction;
    if (pressure && c.shadowStrength>0) {
      Vector3 a=Motion_ObstacleLocal(source,center,inv);
      float a2=MotionVec_Dot(a,a);
      /* Ignore a source embedded in a coarse proxy. A receiver inside any
       * proxy is still rejected, so terrain and rock overlap is harmless. */
      if (a2>=1 && isfinite(a2) &&
          !(fminf(a.x,b.x)>limit || fmaxf(a.x,b.x)<-limit ||
            fminf(a.y,b.y)>limit || fmaxf(a.y,b.y)<-limit ||
            fminf(a.z,b.z)>limit || fmaxf(a.z,b.z)<-limit)) {
        Vector3 d=MotionVec_Sub(b,a);float d2=MotionVec_Dot(d,d);
        if (d2>1e-12f && isfinite(d2)) {
          float u=Motion_Clamp(-MotionVec_Dot(a,d)/d2,0,1);
          if (u>0 && u<1) {
            Vector3 nearest=MotionVec_Add(a,MotionVec_Scale(d,u));
            float q=MotionVec_Dot(nearest,nearest);
            if (q<limit*limit) {
              float hit=1-Motion_ObstacleSmooth((sqrtf(fmaxf(q,0))-1)/c.skinFraction);
              transmission=fminf(transmission,1-c.shadowStrength*hit);
            }
          }
        }
      }
    }
    if (c.deflectionStrength>0 && b2<limit*limit) {
      Vector3 gradient={b.x*inv.x,b.y*inv.y,b.z*inv.z};
      float maxComponent=fmaxf(fabsf(gradient.x),fmaxf(fabsf(gradient.y),fabsf(gradient.z)));
      Vector3 n=maxComponent>0?MotionVec_Normalize(MotionVec_Scale(gradient,1/maxComponent)):(Vector3){0};
      float inward=MotionVec_Dot(value,n);
      if (inward<0) {
        float w=c.deflectionStrength*(1-Motion_ObstacleSmooth((sqrtf(b2)-1)/c.skinFraction));
        value=MotionVec_Sub(value,MotionVec_Scale(n,inward*w));
      }
    }
  }
  return MotionVec_Scale(value,transmission);
}

bool MotionFields_SetObstacles(MotionFieldHandle handle,const MotionObstacle *obstacles,
                              int count,MotionObstacleResponse response) {
  MotionTargetRuntime *t=Motion_FindTarget(handle);
  if (!t || (!t->pressureWave && t->extKind==MOTION_EXT_NONE) || count<0 ||
      count>MOTION_MAX_FIELD_OBSTACLES || (count && !obstacles)) return false;
  if (!count) {t->obstacleCount=0;++s_gpuSceneEpoch;return true;}
  if (!isfinite(response.shadowStrength) || response.shadowStrength<0 || response.shadowStrength>1 ||
      !isfinite(response.deflectionStrength) || response.deflectionStrength<0 || response.deflectionStrength>1 ||
      !isfinite(response.skinFraction) || response.skinFraction<.01f || response.skinFraction>1) return false;
  for (int i=0;i<count;i++) if (!MotionObstacle_IsValid(&obstacles[i])) return false;
  for (int i=0;i<count;i++) {
    const MotionObstacle *o=&obstacles[i];
    t->obstacles[i]=(MotionObstacle){o->center,{1/o->radii.x,1/o->radii.y,1/o->radii.z}};
  }
  t->obstacleResponse=response;t->obstacleCount=count;++s_gpuSceneEpoch;return true;
}

static void Motion_ExtSample(const MotionTargetRuntime *t,const FieldTransform *frame,
    Vector3 p,Vector3 v,const MediumProperties *medium,float age,float dt,float offset,FieldSample *out)
{
  FieldSample sample={0};
  Vector3 obstaclePosition=p;
  const FieldDesc *base=&t->physical;
  Vector3 axis=FieldTransform_Vector(frame,base->flow.axis);
  Vector3 rel=MotionVec_Sub(p,frame->position);
  float life=FieldLifetime_Weight(&base->lifetime,age+base->lifetime.startDelaySec);
  if (t->extKind==MOTION_EXT_TERRAIN) {
    const MotionTerrainWaveDesc *d=&t->ext.terrain.desc;
    Vector3 horizontal={p.x-d->origin.x,0,p.z-d->origin.z};
    float dist=MotionVec_Length(horizontal);if(!isfinite(dist) || dist<=1e-5f) return;
    Vector3 radial=MotionVec_Scale(horizontal,1/dist);
    /* Linearized radial speed during this substep (exact on a radial line). */
    MotionDirectionalWaveDesc wave={.speedMps=d->speedMps,.halfWidthM=d->halfWidthM,.durationSec=d->durationSec};
    float crossTime,crossAge,start=offset==0 && dt>0?age-dt:age;
    float w=Motion_DirectionalWeight(start,dt,dist,MotionVec_Dot(v,radial),&wave,&crossTime,&crossAge);
    if(!(w>0)) return;
    Vector3 at=MotionVec_Add(p,MotionVec_Scale(v,crossTime)),n;float ground;
    if(!Motion_TerrainSample(t,at,&ground,&n)) return;
    obstaclePosition=at;
    float above=at.y-ground;if(above<-.05f || !(above<d->heightBandM)) return;
    radial=MotionVec_Normalize((Vector3){at.x-d->origin.x,0,at.z-d->origin.z});
    if(MotionVec_Dot(radial,radial)<.5f || n.y<=1e-5f) return;
    /* Lift the horizontal radial vector onto the heightfield tangent plane;
     * its XZ projection remains radial even on cross-slopes. */
    Vector3 tangent=MotionVec_Normalize((Vector3){radial.x,-(n.x*radial.x+n.z*radial.z)/n.y,radial.z});
    w*=1-Motion_ExtSmooth(above/d->heightBandM);
    if(d->decayDistanceM>0){float a=d->decayDistanceM/(d->decayDistanceM+d->speedMps*crossAge);w*=a*a;}
    w*=FieldLifetime_Weight(&base->lifetime,crossAge+base->lifetime.startDelaySec);
    sample.forceNewtons=MotionVec_Scale(MotionVec_Add(tangent,MotionVec_Scale(n,d->liftRatio)),d->peakForceN*w);
  } else if(t->extKind==MOTION_EXT_THERMAL) {
    const MotionThermalPlumeDesc *d=&t->ext.thermal;
    if(!(life>0)) return;
    float z=MotionVec_Dot(rel,axis),u=z/d->heightM;
    if(!(u>0 && u<1)) return;
    float radius=d->baseRadiusM+(d->topRadiusM-d->baseRadiusM)*u;
    Vector3 radial=MotionVec_Sub(rel,MotionVec_Scale(axis,z));
    float q=MotionVec_Dot(radial,radial)/(radius*radius);if(!(q<1)) return;
    float w=(1-q)*(1-q)*Motion_ExtSmooth(u/.12f)*Motion_ExtSmooth((1-u)/.22f)*life;
    Vector3 direction=MotionVec_Scale(radial,1/radius);
    Vector3 perturb=MotionVec_Add(MotionVec_Scale(axis,d->updraftMps),
        MotionVec_Add(MotionVec_Scale(direction,-d->entrainmentMps*(1-u)),MotionVec_Scale(MotionVec_Cross(axis,direction),d->swirlMps)));
    perturb=MotionVec_Add(perturb,MotionVec_Add(frame->frameVelocityMps,MotionVec_Cross(frame->angularVelocityRadPerSec,rel)));
    Vector3 deltaAir=MotionVec_Scale(perturb,w);
    if(t->obstacleCount) {
      bool inside;deltaAir=Motion_ObstacleFilter(t,frame->position,p,deltaAir,false,&inside);
      if(inside) return;
    }
    sample.mediumVelocityMps=MotionVec_Add(medium->velocityMps,deltaAir);
    sample.mediumWeight=w;sample.mediumPriority=d->priority;sample.mediumIsAbsolute=true;
  } else if (t->extKind==MOTION_EXT_DIRECTIONAL) {
    const MotionDirectionalWaveDesc *d=&t->ext.directional;
    float start=offset==0 && dt>0?age-dt:age;
    float axial=MotionVec_Dot(rel,axis),axialVel=MotionVec_Dot(v,axis),crossTime,crossAge;
    float w=Motion_DirectionalWeight(start,dt,axial,axialVel,d,&crossTime,&crossAge);
    if (!(w>0)) return;
    rel=MotionVec_Add(rel,MotionVec_Scale(v,crossTime));
    obstaclePosition=MotionVec_Add(p,MotionVec_Scale(v,crossTime));
    float z=MotionVec_Dot(rel,axis);
    float front=d->speedMps*crossAge;
    float radius=d->startRadiusM+(d->endRadiusM-d->startRadiusM)*Motion_Clamp(crossAge/d->durationSec,0,1);
    float r=MotionVec_Length(MotionVec_Sub(rel,MotionVec_Scale(axis,z)));
    if (z<0 || !(r<radius)) return;
    w*=1-Motion_ExtSmooth((r/radius-.65f)/.35f);
    if (d->decayDistanceM>0) {float a=d->decayDistanceM/(d->decayDistanceM+front);w*=a*a;}
    w*=FieldLifetime_Weight(&base->lifetime,crossAge+base->lifetime.startDelaySec);
    sample.forceNewtons=MotionVec_Scale(axis,d->peakForceN*w);
  } else if (t->extKind==MOTION_EXT_TOROIDAL) {
    const MotionToroidalDesc *d=&t->ext.torus;
    if (!(life>0)) return;
    float R=d->majorRadiusM+d->expansionMps*age;
    rel=MotionVec_Sub(rel,MotionVec_Scale(axis,d->travelSpeedMps*age));
    float z=MotionVec_Dot(rel,axis);
    Vector3 radial=MotionVec_Sub(rel,MotionVec_Scale(axis,z));
    float rho=MotionVec_Length(radial),x=(rho-R)/d->tubeRadiusM,y=z/d->tubeRadiusM;
    float q=x*x+y*y;
    if (!(q<1) || !(rho>1e-5f)) return;
    radial=MotionVec_Scale(radial,1/rho);
    float w=(1-q)*(1-q)*life;
    Vector3 circulation=MotionVec_Scale(MotionVec_Sub(MotionVec_Scale(radial,y),MotionVec_Scale(axis,x)),d->circulationMps*(R/rho));
    Vector3 perturb=MotionVec_Add(circulation,MotionVec_Add(MotionVec_Scale(MotionVec_Cross(axis,radial),d->swirlMps),
      MotionVec_Add(MotionVec_Scale(axis,d->travelSpeedMps),MotionVec_Scale(radial,d->expansionMps))));
    perturb=MotionVec_Add(perturb,MotionVec_Add(frame->frameVelocityMps,MotionVec_Cross(frame->angularVelocityRadPerSec,MotionVec_Sub(p,frame->position))));
    Vector3 deltaAir=MotionVec_Scale(perturb,w);
    if(t->obstacleCount) {
      bool inside;deltaAir=Motion_ObstacleFilter(t,frame->position,p,deltaAir,false,&inside);
      if(inside) return;
    }
    sample.mediumVelocityMps=MotionVec_Add(medium->velocityMps,deltaAir);
    sample.mediumWeight=w;sample.mediumPriority=d->priority;sample.mediumIsAbsolute=true;
  } else if (t->extKind==MOTION_EXT_WAKE) {
    const MotionWakeDesc *d=&t->ext.wake.desc;
    if (age<0 || age>=base->lifetime.durationSec) return;
    float best=0;Vector3 perturb={0};
    for (int i=0;i<t->ext.wake.count;i++) {
      const MotionWakePoint *b=&t->ext.wake.points[i];
      const MotionWakePoint *a=(i>0 && !b->breakBefore)?b-1:b;
      if (a->age>age || age-b->age>=d->tailLifetimeSec) continue;
      Vector3 segment=MotionVec_Sub(b->position,a->position);
      float sq=MotionVec_Dot(segment,segment),span=b->age-a->age;
      float maxT=span>0?Motion_Clamp((age-a->age)/span,0,1):1;
      float minT=span>0?Motion_Clamp((age-d->tailLifetimeSec-a->age)/span,0,1):0;
      if (minT>maxT) continue;
      float u=sq>1e-10f?Motion_Clamp(MotionVec_Dot(MotionVec_Sub(p,a->position),segment)/sq,minT,maxT):maxT;
      float born=a->age+span*u,elapsed=age-born;
      if (elapsed<0 || elapsed>=d->tailLifetimeSec) continue;
      Vector3 delta=MotionVec_Sub(p,MotionVec_Add(a->position,MotionVec_Scale(segment,u)));
      float r2=MotionVec_Dot(delta,delta)/(d->radiusM*d->radiusM);
      if (!(r2<1)) continue;
      float w=(1-r2)*(1-r2)*(1-Motion_ExtSmooth(elapsed/d->tailLifetimeSec));
      if (!(w>best)) continue;
      Vector3 source=MotionVec_Add(a->velocity,MotionVec_Scale(MotionVec_Sub(b->velocity,a->velocity),u));
      Vector3 tangent=MotionVec_Normalize(segment);
      if (MotionVec_Dot(tangent,tangent)<.5f) tangent=MotionVec_Normalize(source);
      perturb=MotionVec_Add(MotionVec_Scale(source,d->velocityScale),MotionVec_Scale(MotionVec_Cross(tangent,delta),d->swirlMps/d->radiusM));
      best=w;
    }
    if (!(best>0)) return;
    Vector3 deltaAir=MotionVec_Scale(perturb,best);
    if(t->obstacleCount) {
      bool inside;deltaAir=Motion_ObstacleFilter(t,frame->position,p,deltaAir,false,&inside);
      if(inside) return;
    }
    sample.mediumVelocityMps=MotionVec_Add(medium->velocityMps,deltaAir);
    sample.mediumWeight=best;sample.mediumPriority=d->priority;sample.mediumIsAbsolute=true;
  }
  if (t->obstacleCount && (t->extKind==MOTION_EXT_DIRECTIONAL || t->extKind==MOTION_EXT_TERRAIN)) {
    bool inside;
    sample.forceNewtons=Motion_ObstacleFilter(t,frame->position,obstaclePosition,sample.forceNewtons,true,&inside);
    if (inside) return;
  }
  if (Motion_FiniteVector(sample.forceNewtons) && Motion_FiniteVector(sample.mediumVelocityMps))
    FieldSample_Combine(out,&sample);
}

/* Tái sử dụng trực tiếp localPos và nearestPath từ FieldPreparedQuery (khi đã
 * biết volumeWeight > 0), tránh hoàn toàn việc biến đổi và chiếu lại đường dẫn. */
static bool Motion_PhysicalPathLanePrepared(const FieldDesc *d,
                                            bool hasPathLaneLaw,
                                            MotionFieldHandle handle, float age,
                                            const FieldPreparedQuery *q,
                                            MotionReceiver *receiver,
                                            Vector3 *offset)
{
  if (!hasPathLaneLaw || !receiver || !offset)
    return false;

  for (int i = 0; i < 4; ++i)
    if (receiver->pathLaneFields[i] == handle)
    {
      *offset = receiver->pathLaneOffsets[i];
      return true;
    }

  int slot = -1;
  for (int i = 0; i < 4; ++i)
  {
    MotionFieldHandle h = receiver->pathLaneFields[i];
    if (!h || (!Motion_FindTarget(h) && !Motion_FindGuide(h)))
    {
      slot = i;
      break;
    }
  }
  if (slot < 0)
    return false;

  if (d->preserveSphereOffsets && d->volume.shape == FIELD_SPHERE)
  {
    *offset = FieldGuide_RotateOffset(
        d, MotionVec_Limit(q->localPos, d->volume.radiusM * 0.65f), -age);
    receiver->pathLaneFields[slot] = handle;
    receiver->pathLaneOffsets[slot] = *offset;
    return true;
  }

  MotionPathSample nearest = q->nearestPath;
  Vector3 radial = MotionVec_Sub(q->localPos, nearest.position);
  radial = MotionVec_Sub(
      radial,
      MotionVec_Scale(nearest.tangent, MotionVec_Dot(radial, nearest.tangent)));
  radial = MotionVec_Limit(radial, d->volume.radiusM * 0.65f);
  *offset = MotionPath_LocalOffset(nearest, radial);
  offset->x = 0;
  *offset = FieldGuide_RotatePathLane(d, *offset, -age);
  receiver->pathLaneFields[slot] = handle;
  receiver->pathLaneOffsets[slot] = *offset;
  return true;
}

typedef struct
{
  const FieldDesc *desc;
  float combinedWeight;
  int dragLawCount;
} CachedDragPassItem;

static inline bool Motion_InUnionBounds(Vector3 p, float padding)
{
  return p.x >= s_physicalUnionMin.x - padding &&
         p.x <= s_physicalUnionMax.x + padding &&
         p.y >= s_physicalUnionMin.y - padding &&
         p.y <= s_physicalUnionMax.y + padding &&
         p.z >= s_physicalUnionMin.z - padding &&
         p.z <= s_physicalUnionMax.z + padding;
}

static void Motion_SamplePhysical(Vector3 p, Vector3 v,
                                  const BodyPhysicalProperties *body,
                                  const MediumProperties *medium,
                                  unsigned int mask, MotionReceiver *receiver,
                                  FieldSample *out, float dt, float timeOffset,
                                  bool spatialOnly)
{
  if (s_activePhysicalTargetCount == 0 &&
      (spatialOnly || s_activePhysicalGuideCount == 0))
    return;

  bool zeroOffset = (timeOffset == 0.0f);
  /* Skip the entire target pass outside the union, even with live guides. */
  float sweepPad=s_hasDirectional && dt>0?MotionVec_Length(v)*dt:0;
  const bool outsideTargets = zeroOffset && s_physicalUnionValid &&
      !Motion_InUnionBounds(p, sweepPad);
  if (outsideTargets && (spatialOnly || s_activePhysicalGuideCount == 0))
    return;

  CachedDragPassItem dragQueue[MOTION_FIELDS_MAX_TARGETS + MOTION_FIELDS_MAX_GUIDES];
  int dragCount = 0;

  /* Pass 0: Duyệt qua mảng Broadphase phẳng */
  for (int idx = 0; !outsideTargets && idx < s_activePhysicalTargetCount; ++idx)
  {
    const MotionBroadphaseEntry *bp = &s_physicalTargetBroadphase[idx];
    if (!(bp->receiverMask & mask))
      continue;

    if (zeroOffset && !Motion_InBroadphaseBounds(bp, p, sweepPad))
      continue;

    MotionTargetRuntime *t = &s_targets[bp->runtimeIndex];
    const FieldDesc *d = t->typed ? &t->physical : &t->desc.physicalField;

    if (!zeroOffset)
    {
      float dtBack = fminf(t->age, -timeOffset);
      float speed = (d->trajectory.mode == FIELD_TRAJECTORY_PATH)
                        ? d->trajectory.speedMps
                        : 0.0f;
      Vector3 fVel = t->transportFrame.frameVelocityMps;
      float frameSpeedSq = MotionVec_Dot(fVel, fVel);
      if (frameSpeedSq > 0.0f)
        speed += sqrtf(frameSpeedSq);
      if (!Motion_InBroadphaseBounds(bp, p, speed * dtBack + sweepPad))
        continue;
    }

    float sampleAge = zeroOffset ? t->age : t->age + timeOffset;
    if (sampleAge < d->lifetime.startDelaySec && !t->pressureWave && t->extKind != MOTION_EXT_DIRECTIONAL && t->extKind != MOTION_EXT_TERRAIN)
      continue;

    const FieldTransform *framePtr;
    if (zeroOffset)
    {
      framePtr = &t->transportFrame;
    }
    else
    {
      if (t->cachedSampleAge != sampleAge)
      {
        t->cachedSampleAge = sampleAge;
        t->cachedSampleFrame = FieldTrajectory_Transform(d, sampleAge);
      }
      framePtr = &t->cachedSampleFrame;
    }

    if (t->extKind != MOTION_EXT_NONE) {
      Motion_ExtSample(t,framePtr,p,v,medium,sampleAge - d->lifetime.startDelaySec,dt,timeOffset,out);
      continue;
    }
    if (t->pressureWave) {
      float lifeAge = sampleAge - d->lifetime.startDelaySec;
      float duration = d->lifetime.durationSec;
      Vector3 worldOffset = MotionVec_Sub(p, framePtr->position);
      Vector3 localPos = FieldTransform_LocalVector(framePtr, worldOffset);
      if (!Field_FiniteVector(localPos) || !Field_FiniteVector(worldOffset)) continue;
      float dist = MotionVec_Length(localPos);
      float w = 0.0f;
      float evalLifeAge = lifeAge;
      if (dt > 0.0f && t->waveSpeed > 1e-6f && t->waveHalfWidth > 1e-6f) {
        float lifeStart = (timeOffset == 0.0f) ? (lifeAge - dt) : lifeAge;
        float lifeEnd = lifeStart + dt;
        float lo = fmaxf(0.0f, lifeStart);
        float hi = fminf(duration, lifeEnd);
        if (!(hi > lo)) continue;
        float tA = fmaxf(lo, (dist - t->waveHalfWidth) / t->waveSpeed);
        float tB = fminf(hi, (dist + t->waveHalfWidth) / t->waveSpeed);
        if (!(tB > tA)) continue;
        float u0 = fmaxf(-1.0f, fminf(1.0f, (dist - t->waveSpeed * tB) / t->waveHalfWidth));
        float u1 = fmaxf(-1.0f, fminf(1.0f, (dist - t->waveSpeed * tA) / t->waveHalfWidth));
        float f0 = u0 - u0 * u0 * u0 + 0.5f * u0 * u0 * u0 * fabsf(u0);
        float f1 = u1 - u1 * u1 * u1 + 0.5f * u1 * u1 * u1 * fabsf(u1);
        w = (f1 - f0) * (t->waveHalfWidth / (t->waveSpeed * dt));
        if (!(w > 0.0f)) continue;
        evalLifeAge = 0.5f * (tA + tB);
      } else {
        if (lifeAge < 0.0f || lifeAge >= duration) continue;
        float waveRadius = t->waveSpeed * lifeAge;
        float x = fabsf(dist - waveRadius) / t->waveHalfWidth;
        if (!(x < 1.0f)) continue;
        w = 1.0f - x * x * (3.0f - 2.0f * x);
      }
      float evalRadius = t->waveSpeed * evalLifeAge;
      if (t->waveDecayDistance > 0.0f) {
        float a = t->waveDecayDistance / (t->waveDecayDistance + evalRadius);
        w *= a * a;
      }
      float lifeW = FieldLifetime_Weight(&d->lifetime, evalLifeAge + d->lifetime.startDelaySec);
      if (!(lifeW > 0.0f)) continue;
      FieldPreparedQuery q = {0};
      q.frame = *framePtr;
      q.worldOffset = worldOffset;
      q.localPos = localPos;
      q.hasPathSample = false;
      q.volumeWeight = w;
      q.lifetimeWeight = lifeW;
      q.combinedWeight = w * lifeW;
      FieldSample sample = Field_EvaluatePreparedCore(
          d, evalLifeAge + d->lifetime.startDelaySec, p, v, body, medium, true, true, false, NULL, dt, &q, false);
      if (t->obstacleCount) {
        bool inside;
        sample.forceNewtons = Motion_ObstacleFilter(t, framePtr->position, p, sample.forceNewtons, true, &inside);
      }
      FieldSample_Combine(out, &sample);
      continue;
    }
    /* Tính hình học & trọng số thể tích đúng 1 lần duy nhất cho cả Pass 0 và Pass 1 */
    FieldPreparedQuery q;
    if (!Field_PrepareQueryFast(d, sampleAge, p, framePtr, &q))
      continue;

    if (t->physicalHasNonDrag)
    {
      Vector3 lane = {0};
      const Vector3 *lanePtr =
          Motion_PhysicalPathLanePrepared(d, t->physicalHasPathLane, t->handle,
                                          sampleAge, &q, receiver, &lane)
              ? &lane
              : NULL;
      FieldSample sample = Field_EvaluatePreparedCore(
          d, sampleAge, p, v, body, medium, true, true, false, lanePtr, dt, &q,
          false);
      FieldSample_Combine(out, &sample);
    }
    if (t->physicalDragLawCount > 0)
    {
      dragQueue[dragCount++] =
          (CachedDragPassItem){d, q.combinedWeight, t->physicalDragLawCount};
    }
  }

  if (!spatialOnly && s_activePhysicalGuideCount > 0)
  {
    for (int idx = 0; idx < s_activePhysicalGuideCount; ++idx)
    {
      MotionGuideRuntime *g = &s_guides[s_activePhysicalGuides[idx]];
      MotionPathSample f;
      if (!(g->desc.receiverMask & mask) || !Motion_InGuide(g, p, &f))
        continue;

      const FieldDesc *d = &g->desc.physicalField;
      if (g->age < d->lifetime.startDelaySec)
        continue;

      FieldTransform base = d->transform;
      base.position =
          MotionVec_Add(f.position, MotionPath_WorldOffset(f, base.position));
      base.axisX = MotionPath_WorldOffset(f, base.axisX);
      base.axisY = MotionPath_WorldOffset(f, base.axisY);
      base.axisZ = MotionPath_WorldOffset(f, base.axisZ);
      FieldTransform frame = FieldTrajectory_TransformFrom(d, &base, g->age);

      FieldPreparedQuery q;
      if (!Field_PrepareQueryFast(d, g->age, p, &frame, &q))
        continue;

      if (g->physicalHasNonDrag)
      {
        Vector3 lane = {0};
        const Vector3 *lanePtr =
            Motion_PhysicalPathLanePrepared(d, g->physicalHasPathLane,
                                            g->handle, g->age, &q, receiver,
                                            &lane)
                ? &lane
                : NULL;
        FieldSample sample = Field_EvaluatePreparedCore(
            d, g->age, p, v, body, medium, true, true, false, lanePtr, dt, &q,
            false);
        FieldSample_Combine(out, &sample);
      }
      if (g->physicalDragLawCount > 0)
      {
        dragQueue[dragCount++] =
            (CachedDragPassItem){d, q.combinedWeight, g->physicalDragLawCount};
      }
    }
  }

  /* Pass 1: Tính lực cản (Drag) trực tiếp từ combinedWeight đã lưu ở Pass 0 */
  for (int i = 0; i < dragCount; ++i)
  {
    const CachedDragPassItem *item = &dragQueue[i];
    Field_AccumulateDragPassFast(item->desc, item->combinedWeight,
                                 item->dragLawCount, v, body, medium, out);
  }
}

static bool Motion_ValidBodySample(const BodyPhysicalProperties *b,
                                   const MediumProperties *m,
                                   const ReceiverConstraints *c)
{
  return b && m && c && isfinite(b->massKg) &&
         (b->massKg > 0 || (b->massKg == 0 && c->mode == RECEIVER_TRACER)) &&
         isfinite(b->densityKgM3) && b->densityKgM3 >= 0 &&
         isfinite(b->volumeM3) && b->volumeM3 >= 0 &&
         isfinite(b->projectedAreaM2) && b->projectedAreaM2 >= 0 &&
         isfinite(b->dragCoefficient) && b->dragCoefficient >= 0 &&
         isfinite(b->immersionFraction) && b->immersionFraction >= 0 &&
         b->immersionFraction <= 1 && isfinite(m->densityKgM3) &&
         m->densityKgM3 >= 0 && isfinite(m->dynamicViscosityPaS) &&
         m->dynamicViscosityPaS >= 0 && Motion_FiniteVector(m->velocityMps) &&
         Motion_FiniteVector(m->gravityMps2) && c->mode >= RECEIVER_FREE &&
         c->mode <= RECEIVER_TRACER && Motion_FiniteVector(c->permittedAxes) &&
         c->permittedAxes.x >= 0 && c->permittedAxes.x <= 1 &&
         c->permittedAxes.y >= 0 && c->permittedAxes.y <= 1 &&
         c->permittedAxes.z >= 0 && c->permittedAxes.z <= 1;
}

static inline void Motion_ProjectResponse(const ReceiverConstraints *c,
                                          FieldSample *out)
{
  if (c->mode != RECEIVER_FREE)
    out->controllerCount = 0;
  if (c->mode == RECEIVER_TRACER)
    out->forceNewtons = out->accelerationMps2 = (Vector3){0};
  if (c->mode == RECEIVER_ROOTED)
  {
    out->dragForceNewtons.x *= c->permittedAxes.x;
    out->dragForceNewtons.y *= c->permittedAxes.y;
    out->dragForceNewtons.z *= c->permittedAxes.z;
    out->forceNewtons.x *= c->permittedAxes.x;
    out->forceNewtons.y *= c->permittedAxes.y;
    out->forceNewtons.z *= c->permittedAxes.z;
    out->accelerationMps2.x *= c->permittedAxes.x;
    out->accelerationMps2.y *= c->permittedAxes.y;
    out->accelerationMps2.z *= c->permittedAxes.z;
  }
}

static void Motion_SampleBodyInternal(Vector3 p, Vector3 v,
                                      const BodyPhysicalProperties *body,
                                      const MediumProperties *medium,
                                      const ReceiverConstraints *constraints,
                                      float dt, float timeOffset,
                                      unsigned int mask,
                                      MotionReceiver *receiver,
                                      FieldSample *out)
{
  *out = (FieldSample){0};
  if (s_activeGuideCount > 0 || s_activeLegacyTargetCount > 0 ||
      (receiver && receiver->guide))
  {
    MotionFieldSample legacy = {0};
    if (constraints->mode == RECEIVER_TRACER)
    {
      /* Wind owns legacy tracer publication. */
    }
    else if (constraints->mode == RECEIVER_ROOTED)
    {
      Motion_SampleAnchoredLegacy(p, v, body->massKg, dt, mask, &legacy);
    }
    else
    {
      Motion_SampleLegacy(p, v, body->massKg, dt, mask, receiver, &legacy);
    }
    out->forceNewtons = legacy.forceNewtons;
    out->accelerationMps2 = legacy.accelerationMps2;
    out->mediumVelocityMps = legacy.airflowVelocity;
    if (MotionVec_Dot(legacy.airflowVelocity, legacy.airflowVelocity) > 0.0f)
    {
      out->mediumWeight = 1;
      out->mediumPriority = -2147483647;
    }
  }
  Motion_SamplePhysical(p, v, body, medium, mask, receiver, out, dt, timeOffset,
                        false);
  Motion_ProjectResponse(constraints, out);
}

void MotionFields_SampleExternalBodyStep(Vector3 p, Vector3 v,
                                         const BodyPhysicalProperties *body,
                                         const MediumProperties *medium,
                                         const ReceiverConstraints *c, float dt,
                                         unsigned int mask, FieldSample *out)
{
  if (!out)
    return;
  *out = (FieldSample){0};
  if (!Motion_ValidBodySample(body, medium, c) || !Motion_FiniteVector(p) ||
      !Motion_FiniteVector(v) || !isfinite(dt) || dt < 0 ||
      c->mode == RECEIVER_STATIC || c->mode == RECEIVER_KINEMATIC)
    return;
  Motion_SamplePhysical(p, v, body, medium, mask, NULL, out, dt, 0, false);
  Motion_ProjectResponse(c, out);
}

void MotionFields_SampleExternalBody(Vector3 p, Vector3 v,
                                     const BodyPhysicalProperties *body,
                                     const MediumProperties *medium,
                                     const ReceiverConstraints *c,
                                     unsigned int mask, FieldSample *out)
{
  MotionFields_SampleExternalBodyStep(p, v, body, medium, c, 0, mask, out);
}

void MotionFields_SampleBodyAtOffset(Vector3 p, Vector3 v,
                                     const BodyPhysicalProperties *body,
                                     const MediumProperties *medium,
                                     const ReceiverConstraints *constraints,
                                     float dt, float timeOffset,
                                     unsigned int mask,
                                     MotionReceiver *receiver,
                                     FieldSample *out)
{
  if (!out)
    return;
  *out = (FieldSample){0};
  float maxBackOffset = fmaxf(s_updateDt, dt) + 1e-5f;
  if (!Motion_ValidBodySample(body, medium, constraints) ||
      !Motion_FiniteVector(p) || !Motion_FiniteVector(v) || !isfinite(dt) ||
      dt < 0 || !isfinite(timeOffset) || timeOffset > 0 ||
      (s_updateDt > 0.0f && timeOffset < -maxBackOffset) ||
      constraints->mode == RECEIVER_STATIC ||
      constraints->mode == RECEIVER_KINEMATIC)
    return;

  Motion_SampleBodyInternal(p, v, body, medium, constraints, dt, timeOffset,
                            mask, receiver, out);
}

void MotionFields_SampleSpatialBodyAtOffset(
    Vector3 p, Vector3 v, const BodyPhysicalProperties *body,
    const MediumProperties *medium, const ReceiverConstraints *constraints,
    float dt, float timeOffset, unsigned int mask, MotionReceiver *receiver,
    FieldSample *out)
{
  if (!out)
    return;
  *out = (FieldSample){0};
  float maxBackOffset = fmaxf(s_updateDt, dt) + 1e-5f;
  if (!Motion_ValidBodySample(body, medium, constraints) ||
      !Motion_FiniteVector(p) || !Motion_FiniteVector(v) || !isfinite(dt) ||
      dt < 0 || !isfinite(timeOffset) || timeOffset > 0 ||
      (s_updateDt > 0.0f && timeOffset < -maxBackOffset) ||
      constraints->mode == RECEIVER_STATIC ||
      constraints->mode == RECEIVER_KINEMATIC)
    return;
  Motion_SamplePhysical(p, v, body, medium, mask, receiver, out, dt, timeOffset,
                        true);
  Motion_ProjectResponse(constraints, out);
}

void MotionFields_PackGpu(MotionGpuScene *out)
{
  if (!out)
    return;
  if (s_gpuSceneCachedEpoch != s_gpuSceneEpoch)
  {
    s_gpuSceneCache.meta[0] = 0;
    s_gpuSceneCache.meta[1] = MOTION_GPU_ABI_VERSION;
    s_gpuSceneCache.meta[2] = s_gpuSceneCache.meta[3] = 0;
    int maxGpuFields = (int)(sizeof(s_gpuSceneCache.fields) / sizeof(s_gpuSceneCache.fields[0]));
    uint32_t hasDrag = 0;
    for (int idx = 0; idx < s_activeTargetCount; idx++)
    {
      if ((int)s_gpuSceneCache.meta[0] >= maxGpuFields)
        break;
      const MotionTargetRuntime *t = &s_targets[s_activeTargets[idx]];
      const FieldDesc *d = t->typed                   ? &t->physical
                           : t->desc.usePhysicalField ? &t->desc.physicalField
                                                      : NULL;
      if (t->handle && d)
      {
        if (t->physicalDragLawCount > 0)
          hasDrag = 1;
        MotionGpuField *packed = &s_gpuSceneCache.fields[s_gpuSceneCache.meta[0]];
        MotionGpu_PackField(d, t->handle, t->age, packed);
        if (!packed->identity[0]) continue;
        if (t->pressureWave) {
          packed->identity[3] = MOTION_GPU_FLAG_PRESSURE_WAVE;
          packed->halfExtents = (Vector4){t->waveSpeed, t->waveHalfWidth,
                                        t->waveDecayDistance, -d->forceLaws[0].magnitudeNewtons};
          packed->flowParams.w = 0;
          packed->volume.w = 0;
          memset(packed->laws, 0, sizeof(packed->laws));
        }
        if (t->extKind != MOTION_EXT_NONE) {
          packed->flowParams.w=0;packed->volume.w=0;
          memset(packed->laws,0,sizeof(packed->laws));
          if (t->extKind==MOTION_EXT_TOROIDAL) {
            const MotionToroidalDesc *x=&t->ext.torus;
            packed->identity[3]=MOTION_GPU_FLAG_TOROIDAL;
            packed->halfExtents=(Vector4){x->majorRadiusM,x->tubeRadiusM,x->circulationMps,x->swirlMps};
            packed->capsuleA=(Vector4){x->travelSpeedMps,x->expansionMps,0,0};
            packed->capsuleB.w=(float)x->priority;
          } else if(t->extKind==MOTION_EXT_DIRECTIONAL) {
            const MotionDirectionalWaveDesc *x=&t->ext.directional;
            packed->identity[3]=MOTION_GPU_FLAG_DIRECTIONAL_WAVE;
            packed->halfExtents=(Vector4){x->speedMps,x->halfWidthM,x->decayDistanceM,x->peakForceN};
            packed->capsuleA=(Vector4){x->startRadiusM,x->endRadiusM,0,0};
          } else if(t->extKind==MOTION_EXT_TERRAIN) {
            const MotionTerrainWaveDesc *x=&t->ext.terrain.desc;
            packed->identity[3]=MOTION_GPU_FLAG_TERRAIN_WAVE;
            packed->halfExtents=(Vector4){x->speedMps,x->halfWidthM,x->decayDistanceM,x->peakForceN};
            packed->capsuleA=(Vector4){t->ext.terrain.x0,t->ext.terrain.z0,t->ext.terrain.cell,x->heightBandM};
            packed->capsuleB.x=x->liftRatio;
            for(int j=0;j<64;j++) {
              int k=4*j;const float *h=t->ext.terrain.heights;const unsigned char *v=t->ext.terrain.valid;
              packed->points[j]=(Vector4){h[k],h[k+1],h[k+2],h[k+3]};
              packed->tangents[j]=(Vector4){v[k],v[k+1],v[k+2],v[k+3]};
            }
          } else if(t->extKind==MOTION_EXT_THERMAL) {
            const MotionThermalPlumeDesc *x=&t->ext.thermal;
            packed->identity[3]=MOTION_GPU_FLAG_THERMAL_PLUME;
            packed->halfExtents=(Vector4){x->heightM,x->baseRadiusM,x->topRadiusM,x->updraftMps};
            packed->capsuleA=(Vector4){x->entrainmentMps,x->swirlMps,0,0};
            packed->capsuleB.w=(float)x->priority;
          } else {
            const MotionWakeDesc *x=&t->ext.wake.desc;
            packed->identity[3]=MOTION_GPU_FLAG_WAKE;
            packed->halfExtents=(Vector4){x->radiusM,x->tailLifetimeSec,x->velocityScale,x->swirlMps};
            packed->capsuleA=MotionGpu_V4(t->physicalBoundsMin,(float)t->ext.wake.count);
            packed->capsuleB=MotionGpu_V4(t->physicalBoundsMax,(float)x->priority);
            for(int j=0;j<t->ext.wake.count;j++) {
              const MotionWakePoint *q=&t->ext.wake.points[j];
              packed->points[j]=MotionGpu_V4(q->position,q->age);
              packed->tangents[j]=MotionGpu_V4(q->velocity,q->breakBefore?1:0);
            }
          }
        }
        if (t->obstacleCount) {
          packed->identity[3]|=MOTION_GPU_FLAG_OBSTACLES;
          packed->flowParams=(Vector4){(float)t->obstacleCount,t->obstacleResponse.shadowStrength,t->obstacleResponse.deflectionStrength,0};
          packed->flowAxis.w=t->obstacleResponse.skinFraction;
          for(int j=0;j<t->obstacleCount;j++) {
            packed->trajectory[j]=MotionGpu_V4(t->obstacles[j].center,0);
            packed->normals[j]=MotionGpu_V4(t->obstacles[j].radii,0);
          }
        }
        ++s_gpuSceneCache.meta[0];
      }
    }
    s_gpuSceneCache.meta[2] = hasDrag;
    s_gpuSceneCachedEpoch = s_gpuSceneEpoch;
  }

  memcpy(out->meta, s_gpuSceneCache.meta, sizeof(out->meta));
  out->zoneDirectionStrength = out->zoneNoise = (Vector4){0};
  const ForceField *zone = WindZone_GetField();
  if (zone && zone->layerCount > 0)
  {
    out->zoneDirectionStrength =
        MotionGpu_V4(zone->layers[0].direction, zone->layers[0].strength);
    if (zone->layerCount > 1)
      out->zoneNoise = (Vector4){zone->layers[1].strength,
                                 zone->layers[1].noiseScale,
                                 zone->layers[1].noiseSpeed, 1};
    else
      out->zoneNoise.w = 1;
  }
  if (s_gpuSceneCache.meta[0] > 0)
  {
    memcpy(out->fields, s_gpuSceneCache.fields,
           (size_t)s_gpuSceneCache.meta[0] * sizeof(MotionGpuField));
  }
}

void MotionFields_SampleBody(Vector3 p, Vector3 v,
                             const BodyPhysicalProperties *body,
                             const MediumProperties *medium,
                             const ReceiverConstraints *constraints, float dt,
                             unsigned int mask, MotionReceiver *receiver,
                             FieldSample *out)
{
  MotionFields_SampleBodyAtOffset(p, v, body, medium, constraints, dt, 0, mask,
                                  receiver, out);
}

void MotionFields_Sample(Vector3 p, Vector3 v, float mass, float dt,
                         unsigned int mask, MotionReceiver *receiver,
                         MotionFieldSample *out)
{
  if (!out)
    return;
  if (!Motion_FiniteVector(p) || !Motion_FiniteVector(v) || !isfinite(mass) ||
      mass <= 0.0f || !isfinite(dt) || dt < 0.0f)
  {
    *out = (MotionFieldSample){0};
    if (s_activeGuideCount == 0 && s_activeLegacyTargetCount == 0 && receiver &&
        receiver->guide)
    {
      MotionReceiver_ClearGuide(receiver);
    }
    return;
  }
  BodyPhysicalProperties body = {.massKg = mass, .immersionFraction = 1.0f};
  MediumProperties medium = {.densityKgM3 = 1.225f,
                             .gravityMps2 = {0, -9.81f, 0}};
  ReceiverConstraints constraints = {.mode = RECEIVER_FREE};
  FieldSample sample;
  Motion_SampleBodyInternal(p, v, &body, &medium, &constraints, dt, 0.0f, mask,
                            receiver, &sample);
  *out = (MotionFieldSample){
      .forceNewtons = sample.forceNewtons,
      .accelerationMps2 = sample.accelerationMps2,
      .airflowVelocity = sample.mediumVelocityMps,
      .captured = receiver && receiver->guide && !receiver->arrived};
}

void MotionFields_SampleAnchored(Vector3 p, Vector3 v, float mass, float dt,
                                 unsigned int mask, MotionFieldSample *out)
{
  if (!out)
    return;
  if (!Motion_FiniteVector(p) || !Motion_FiniteVector(v) || !isfinite(mass) ||
      mass <= 0.0f || !isfinite(dt) || dt < 0.0f)
  {
    *out = (MotionFieldSample){0};
    return;
  }
  BodyPhysicalProperties body = {.massKg = mass, .immersionFraction = 1.0f};
  MediumProperties medium = {.densityKgM3 = 1.225f,
                             .gravityMps2 = {0, -9.81f, 0}};
  ReceiverConstraints constraints = {
      .mode = RECEIVER_ROOTED, .permittedAxes = {1, 1, 1}};
  FieldSample sample;
  Motion_SampleBodyInternal(p, v, &body, &medium, &constraints, dt, 0.0f, mask,
                            NULL, &sample);
  *out = (MotionFieldSample){
      .forceNewtons = sample.forceNewtons,
      .accelerationMps2 = sample.accelerationMps2,
      .airflowVelocity = sample.mediumVelocityMps,
      .captured =
          MotionVec_Dot(sample.forceNewtons, sample.forceNewtons) > 0.0f};
}

int MotionFields_CollectFogCarvers(MotionFogCarverDesc *out, int maxCount)
{
  if (!out || maxCount <= 0) return 0;
  int count = 0;
  for (int idx = 0; idx < s_activeTargetCount && count < maxCount; ++idx) {
    const MotionTargetRuntime *t = &s_targets[s_activeTargets[idx]];
    if (!t->handle || !t->typed) continue;
    const FieldDesc *d = &t->physical;
    float lifeW = FieldLifetime_Weight(&d->lifetime, t->age);
    if (!(lifeW > 0.01f)) continue;
    float lifeAge = t->age - d->lifetime.startDelaySec;
    if (lifeAge < 0.0f) continue;

    if (t->pressureWave) {
      float frontR = t->waveSpeed * lifeAge;
      if (frontR <= 0.05f) continue;
      out[count++] = (MotionFogCarverDesc){
        .shape = 0, /* sphere */
        .start = t->transportFrame.position,
        .radius = frontR + t->waveHalfWidth,
        .strength = Motion_Clamp(0.85f * lifeW, 0.0f, 1.0f),
        .softness = Motion_Clamp(t->waveHalfWidth / fmaxf(frontR + t->waveHalfWidth, 0.1f), 0.12f, 0.85f),
        .rimCompression = 0.65f * lifeW,
        .rimWidth = fmaxf(0.45f, t->waveHalfWidth * 1.4f),
      };
    } else if (t->extKind == MOTION_EXT_DIRECTIONAL) {
      const MotionDirectionalWaveDesc *w = &t->ext.directional;
      if (w->suppressFogCarver) continue;
      float front = w->speedMps * lifeAge;
      float u = w->durationSec > 1e-4f ? Motion_Clamp(lifeAge / w->durationSec, 0.0f, 1.0f) : 0.0f;
      float coneR = w->startRadiusM + (w->endRadiusM - w->startRadiusM) * u;
      out[count++] = (MotionFogCarverDesc){
        .shape = 3, /* directional wave */
        .start = t->transportFrame.position,
        .end = FieldTransform_Vector(&t->transportFrame, d->flow.axis),
        .radius = fmaxf(0.25f, w->halfWidthM),
        .strength = Motion_Clamp(0.95f * lifeW, 0.0f, 1.0f),
        .softness = 0.26f,
        .rimCompression = 1.15f * lifeW,
        .rimWidth = fmaxf(0.4f, w->halfWidthM * 1.15f),
        .waveFrontDist = front,
        .waveStartRadius = w->startRadiusM,
        .waveEndRadius = fmaxf(coneR, 0.25f),
      };
    } else if (t->extKind == MOTION_EXT_TERRAIN) {
      const MotionTerrainWaveDesc *w = &t->ext.terrain.desc;
      if (w->suppressFogCarver) continue;
      float front = w->speedMps * lifeAge;
      if (front <= 0.05f) continue;
      out[count++] = (MotionFogCarverDesc){
        .shape = 0, /* sphere */
        .start = w->origin,
        .radius = front + w->halfWidthM,
        .strength = Motion_Clamp(0.95f * lifeW, 0.0f, 1.0f),
        .softness = 0.24f,
        .rimCompression = 1.35f * lifeW,
        .rimWidth = fmaxf(0.45f, w->halfWidthM * 1.25f),
      };
    } else if (t->extKind == MOTION_EXT_WAKE && t->ext.wake.count >= 2) {
      /* Emit latest wake segment as a capsule corridor through mist. */
      int n = t->ext.wake.count;
      const MotionWakePoint *a = &t->ext.wake.points[n - 2];
      const MotionWakePoint *b = &t->ext.wake.points[n - 1];
      if (!b->breakBefore) {
        float elapsed = lifeAge - b->age;
        float fade = t->ext.wake.desc.tailLifetimeSec > 1e-4f
                         ? Motion_Clamp(1.0f - elapsed / t->ext.wake.desc.tailLifetimeSec, 0.0f, 1.0f)
                         : 0.0f;
        if (fade > 0.05f) {
          out[count++] = (MotionFogCarverDesc){
            .shape = 1, /* capsule */
            .start = a->position,
            .end = b->position,
            .radius = fmaxf(0.35f, t->ext.wake.desc.radiusM),
            .strength = Motion_Clamp(0.96f * fade, 0.0f, 1.0f),
            .softness = 0.22f,
            .rimCompression = 1.25f * fade,
            .rimWidth = 0.50f,
          };
        }
      }
    } else if (d->flow.enabled && fabsf(d->flow.procedural.swirlSpeedMps) > 4.0f && d->volume.radiusM > 0.5f) {
      /* Strong vortex eye creates a calm eye in surrounding mist. */
      out[count++] = (MotionFogCarverDesc){
        .shape = 0, /* sphere */
        .start = t->transportFrame.position,
        .radius = d->volume.radiusM * 0.38f,
        .strength = Motion_Clamp(0.65f * lifeW, 0.0f, 1.0f),
        .softness = 0.55f,
        .rimCompression = 0.60f * lifeW,
        .rimWidth = fmaxf(0.4f, d->volume.radiusM * 0.25f),
      };
    }
  }
  return count;
}
