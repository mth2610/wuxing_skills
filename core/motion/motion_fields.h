#ifndef CORE_MOTION_FIELDS_H
#define CORE_MOTION_FIELDS_H
#include "core/force_field.h"
#include "core/motion/motion_flow.h"
#include "core/motion/physical_field.h"
#include "core/motion/motion_frame.h"
#include "core/motion/motion_path.h"
#include "core/motion/motion_path_transport.h"
#include "core/motion/motion_profile.h"
#include "core/wind/wind_types.h"
#include <stdint.h>
#include "core/motion/motion_obstacles.h"
#define MOTION_FIELDS_MAX_GUIDES 16
#define MOTION_FIELDS_MAX_TARGETS 32
#define MOTION_ARRIVAL_MAX_TARGETS 3
/* Generation-checked owned field handles. Zero is invalid. Pool exhaustion
 * fails rather than replacing an unrelated live field. */
#define MOTION_FIELD_INVALID ((MotionFieldHandle)0)
/* Bit masks are stable. Legacy ALL intentionally excludes newly added
 * components; zero descriptor masks select ALL_COMPONENTS. */
typedef enum {
  MOTION_RECEIVER_PARTICLE = 1,
  MOTION_RECEIVER_FOLIAGE = 2,
  MOTION_RECEIVER_ALL = 3, /* Historical particle + foliage mask. */
  MOTION_RECEIVER_TRAIL = 4,
  MOTION_RECEIVER_MESH = 8,
  MOTION_RECEIVER_ALL_COMPONENTS = 15,
  MOTION_RECEIVER_FOG = 16,
  MOTION_RECEIVER_CLOTH = 32,
  MOTION_RECEIVER_WATER = 64,
  MOTION_RECEIVER_GRANULAR = 128,
  MOTION_RECEIVER_ALL_ENV = 255
} MotionReceiverMask;
typedef enum {
  MOTION_FORMATION_STREAM,
  MOTION_FORMATION_SHELL
} MotionFormation;
typedef enum { MOTION_GUIDE_SUSTAINED, MOTION_GUIDE_PULSE } MotionGuideMode;
typedef enum {
  MOTION_ARRIVAL_RELEASE,
  MOTION_ARRIVAL_DESTROY,
  MOTION_ARRIVAL_HOLD,
  MOTION_ARRIVAL_ORBIT
} MotionArrivalMode;
/* Independently spawnable field. Data is copied; positions/layers are world
 * space on direct creation. Arrival templates are translated so origin is B.
 * Force layers produce Newtons; Wind/shared flow velocities use m/s.
 * All three compose; zero airflow/flow strength disables that component. */
typedef struct MotionTargetDesc {
  Vector3 center;
  float radius, duration, attackTime, fadeTime;
  unsigned int receiverMask;
  ForceField field;
  VorticleData airflow; /* Zero strength disables the Wind primitive. */
  MotionFlowDesc flow;
  Vector3 flowAxis; /* Zero defaults to world Y. */
  FieldDesc physicalField;
  bool usePhysicalField;
} MotionTargetDesc;
typedef struct MotionArrivalEvent {
  MotionFieldHandle guide;
  Vector3 target, position, velocity;
} MotionArrivalEvent;
/* Fires once per guide, after the first swept receiver arrival. Callback must
 * not reset/update the registry or recursively update particles. Templates
 * below can create independent fields without requiring a callback. */
typedef void (*MotionArrivalCallback)(const MotionArrivalEvent *event,
                                      void *userData);
typedef struct MotionArrivalProfile {
  MotionArrivalMode mode;
  float radius;
  float orbitRadius;
  MotionFlowDesc flow;
  Vector3 orbitAxis;
  Vector3 impulseNs; /* Per arriving receiver, applied by body integration. */
  /* Optional complete post-arrival body profile; copied by compatible body receivers.
   * Free foliage substitutes its own mass when inverseMassKg <= 0. */
  bool overrideDynamics;
  MotionBodyProfile dynamics;
  int targetCount;
  MotionTargetDesc targets[MOTION_ARRIVAL_MAX_TARGETS];
  MotionArrivalCallback callback;
  void *userData;
} MotionArrivalProfile;
/* Guiding field and target fields have separate ownership/lifetimes. Count=0
 * VFX can create only this field and catch already-spawned compatible bodies.
 * SHELL follows a shared advancing centre, preserving each captured offset.
 * STREAM guides each receiver along its own local path progress. */
typedef struct MotionGuideDesc {
  MotionPath path;
  MotionFormation formation;
  MotionGuideMode mode;
  float duration, radius, pulseLength, speed;
  float maxForceNewtons; /* Legacy configuration adapter into controller. */
  MotionFlowDesc flow;
  /* Publish a bounded Wind approximation for tracers and anchored vegetation.
   * Pulse follows the advancing path head; sustained uses three path samples.
   * Uses existing gust/vortex/turbulence primitives, not exact curl noise.
   * Defaults false; expires/stops with this guide, never spawns a target blast. */
  bool affectWind;
  /* Smooth tube falloff is derived from geometry. Positive endpoint scales
   * interpolate by normalized arc length; zero means
   * 1 for backwards-compatible zero-initialized descriptors. */
  float radiusScaleStart, radiusScaleEnd;
  float speedScaleStart, speedScaleEnd;
  bool preserveStreamLanes;
  /* Stiffness derives from force budget / quarter tube radius. Critical
   * damping is computed from each receiver's actual mass; no tuned frequency,
   * steering multiplier or reference mass is needed. All guide forces are N. */
  float attackTime, fadeTime;
  unsigned int receiverMask;
  /* Additional Newton force layers travel in the sampled local path frame.
   * Origin/direction are local metres/unit vectors; use ordinary force
   * primitives for curl, radial attraction, drag, etc. */
  ForceField field;
  MotionArrivalProfile arrival;
  FieldDesc physicalField; /* Additional typed field in the local path frame. */
  bool usePhysicalField;
  GuideController controller;
} MotionGuideDesc;
/* Caller-owned per receiver; never shared across particles. All zero is free.
 * One guide captures a receiver at a time; other target fields still compose.
 */
typedef struct MotionReceiver {
  MotionFieldHandle guide;
  Vector3 localOffset;
  float distance, flowTime;
  int segment;
  bool arrived;
  /* Receiver-owned lanes/entry offsets for physical tubes and guided spheres.
   * Legacy guide release/capture preserves these independent field bindings. */
  MotionFieldHandle pathLaneFields[4];
  Vector3 pathLaneOffsets[4]; /* Tube: tangent/normal/binormal; sphere: local XYZ. */
} MotionReceiver;
typedef struct MotionFieldSample {
  Vector3 forceNewtons, airflowVelocity;
  bool captured;
  Vector3 accelerationMps2;
} MotionFieldSample;
MotionGuideDesc MotionGuide_Default(void);
MotionTargetDesc MotionTarget_Default(void);
FieldDesc MotionField_Default(void);
/* Copies descriptors and paths into the generation-checked target pool.
 * Typed fields are packed by MotionFields_PackGpu for the typed GPU path. */
MotionFieldHandle MotionFields_CreateField(const FieldDesc *desc);
/* Opt-in for spherical/directional/terrain pressure, torus, wake and thermal
 * plume only. Copies at most 24 static world-space proxies. Count=0 clears.
 * For a moving effect collect a corridor-sized snapshot or refresh it. A map
 * switch must stop old fields. Invalid input leaves the previous snapshot intact. */
bool MotionFields_SetObstacles(MotionFieldHandle handle, const MotionObstacle *obstacles,
                              int count, MotionObstacleResponse response);
/* Updates the base frame of an owned typed field without resetting its age,
 * handle or receiver lanes. Does not move receivers. frameVelocityMps is
 * metadata for field laws, not an implicit position integration request.
 * Legacy guide/target handles and invalid transforms are rejected. */
bool MotionFields_SetTransform(MotionFieldHandle handle,const FieldTransform *transform);
/* Bind an owned typed field to a shared rigid frame. NULL localFrame is identity.
 * Resolve immediately and once per registry update, never per receiver/node.
 * Zero frame unbinds preserving the last world pose and clearing velocity. Destroyed frames
 * freeze that transform and clear frame velocity. SetTransform also unbinds.
 * Update frames before MotionFields_Update; no automatic receiver teleport. */
bool MotionFields_BindFrame(MotionFieldHandle handle,MotionFrameHandle frame,
                           const FieldTransform *localFrame);
/* Resolve frame updates made by choreography after the registry update,
 * without aging fields. Unchanged frame revisions incur no bounds rebuild. */
void MotionFields_RefreshFrames(void);

/* Ergonomic builder helpers:
 * 1. Spawn a static spherical attraction field that pulls receivers towards center for durationSec. */
MotionFieldHandle MotionFields_SpawnStaticAttractor(Vector3 center, float radiusM,
                                                    float pullStrengthN, float durationSec,
                                                    float attackSec, float fadeSec);

/* 2. Spawn a moving guide field traveling along path at speedMps with pull, swirl, and turbulence. */
MotionFieldHandle MotionFields_SpawnMovingGuide(const MotionPath *path, float speedMps,
                                                float radiusM, float pullStrengthN,
                                                float swirlSpeedMps, float turbulenceSpeedMps,
                                                float durationSec);

/* 3. Spawn a static spherical vortex with rotational swirl and inward pull. */
MotionFieldHandle MotionFields_SpawnStaticVortex(Vector3 center, Vector3 axis, float radiusM,
                                                 float swirlSpeedMps, float inwardPullN,
                                                 float durationSec, float attackSec, float fadeSec);

/* 4. Spawn a vertical-axis moving tornado along path with frame-velocity tracking and updraft. */
MotionFieldHandle MotionFields_SpawnMovingTornado(const MotionPath *path, float travelSpeedMps,
                                                  float radiusM, float pullStrengthN,
                                                  float swirlSpeedMps, float updraftMps,
                                                  float durationSec);

/* 5. Spawn a vertical capsule-shaped tornado column (static if path == NULL, or moving along path)
 * affecting all receivers (particles, foliage, trails, granular DEM) with swirl, updraft,
 * inward radial attraction, and curl turbulence wake. */
MotionFieldHandle MotionFields_SpawnTornadoColumn(Vector3 origin, const MotionPath *path,
                                                  float travelSpeedMps, float radiusM,
                                                  float heightM, float inwardPullN,
                                                  float swirlSpeedMps, float updraftMps,
                                                  float turbulenceSpeedMps, float durationSec);

/* 6. Spawn a spherical outward Haboob / blast radial burst with upward loft and curl wake. */
MotionFieldHandle MotionFields_SpawnRadialBurst(Vector3 center, float radiusM,
                                                float outwardForceN, float upwardAccelMps2,
                                                float turbulenceSpeedMps, float durationSec,
                                                float attackSec, float fadeSec);

/* CPU/GPU expanding spherical pressure shell, using the same owned field
 * registry, receiver masks and lifetime controls as typed fields.
 * Positive peakForceN pushes out, negative pulls in. HalfWidth is the
 * half thickness of the front; decayDistance=0 disables radial decay.
 * Packed using the reserved pressure-wave flag; not published to Wind.
 * GPU support requires matching motion_fields.glsl and a typed receiver.
 * Narrow fronts require receiver substeps (speedMps * dt <= halfWidthM).
 * This is a prescribed Newton force, not a fluid pressure solver. */
MotionFieldHandle MotionFields_SpawnPressureWave(Vector3 center,
    float speedMps, float halfWidthM, float peakForceN, float decayDistanceM,
    float durationSec, float attackSec, float fadeSec, unsigned int receiverMask);

/* Analytic VFX primitives, world-space spawn. All use the existing target pool.
 * Axis is normalized on creation. Zero receiverMask selects all components.
 * Toroidal flow and wake are absolute medium = ordinary air + local perturbation;
 * equal priorities blend using the existing FlowField contract. They are not
 * Wind vorticles and require a receiver with airflow coupling. */
#define MOTION_WAKE_MAX_SAMPLES 64

typedef struct MotionToroidalDesc {
  Vector3 center, axis;
  float majorRadiusM, tubeRadiusM;
  float circulationMps, swirlMps; /* signed poloidal / azimuthal circulation */
  float travelSpeedMps, expansionMps; /* signed axial travel, nonnegative expansion */
  float durationSec, attackSec, fadeSec;
  int priority;
  unsigned int receiverMask;
} MotionToroidalDesc;
MotionFieldHandle MotionFields_SpawnToroidalFlow(const MotionToroidalDesc *desc);

typedef struct MotionDirectionalWaveDesc {
  Vector3 origin, axis;
  float speedMps, halfWidthM, peakForceN, decayDistanceM;
  float startRadiusM, endRadiusM; /* equal = disk, increasing = cone, decreasing = converging */
  float durationSec, attackSec, fadeSec;
  unsigned int receiverMask;
  bool suppressFogCarver;
} MotionDirectionalWaveDesc;
/* Axial force front. dt>0 integrates the axial envelope over the substep using
 * constant receiver velocity; transverse/lifetime/decay use crossing midpoint.
 * Negative time offsets denote step start; zero offset denotes step end.
 * dt=0 samples instantaneously. No terrain occlusion or fluid pressure solve. */
MotionFieldHandle MotionFields_SpawnDirectionalPressureWave(const MotionDirectionalWaveDesc *desc);

/* Ground wave snapshots a local 16x16 heightfield at creation. Callback is
 * borrowed only during Spawn; false marks a missing sample. Horizontal radial
 * travel, not geodesic travel. World anchored; no transform/frame binding. */
#define MOTION_TERRAIN_WAVE_GRID_SIZE 16
typedef bool (*MotionTerrainHeightFn)(float x,float z,void *userData,float *outHeight);
typedef struct MotionTerrainWaveDesc {
    Vector3 origin;
    float speedMps, halfWidthM, peakForceN, decayDistanceM;
    float heightBandM, liftRatio;
    float durationSec, attackSec, fadeSec;
    unsigned int receiverMask;
    bool suppressFogCarver;
} MotionTerrainWaveDesc;
MotionFieldHandle MotionFields_SpawnTerrainPressureWave(const MotionTerrainWaveDesc *desc,
    MotionTerrainHeightFn sampleHeight,void *userData);

/* Artistic convective plume: widening updraft, inward entrainment and optional
 * swirl, expressed as an absolute medium perturbation (m/s), not a heat solver. */
typedef struct MotionThermalPlumeDesc {
    Vector3 origin, axis;
    float heightM, baseRadiusM, topRadiusM;
    float updraftMps, entrainmentMps, swirlMps;
    float durationSec, attackSec, fadeSec;
    int priority;
    unsigned int receiverMask;
} MotionThermalPlumeDesc;
MotionFieldHandle MotionFields_SpawnThermalPlume(const MotionThermalPlumeDesc *desc);

typedef struct MotionWakeDesc {
  float radiusM, tailLifetimeSec, emissionDurationSec;
  float velocityScale, swirlMps; /* source velocity transfer, signed swirl */
  int priority;
  unsigned int receiverMask;
} MotionWakeDesc;
/* Record once per simulation tick, after MotionFields_Update and before
 * receivers/upload. Positions/velocities are world space. A discontinuity
 * breaks the segment, without deleting the older wake. Same-age samples replace
 * the last sample unless discontinuous. Adaptive time cadence retains a live
 * head and limits oversampling at high FPS; oldest record is evicted at capacity.
 * Very sharp turns between retained points are approximated by straight segments.
 * Stop removes immediately; EndWake stops recording and lets the tail decay. */
MotionFieldHandle MotionFields_CreateWake(const MotionWakeDesc *desc);
bool MotionFields_RecordWake(MotionFieldHandle handle, Vector3 position,
                             Vector3 velocityMps, bool discontinuity);
bool MotionFields_EndWake(MotionFieldHandle handle);

/* Shared sinuous tornado spine & 3-zone meteorological funnel radius profile
 * (sweeping ground base skirt + tapered waist + expanding anvil crown).
 * Mirrors sand_funnel.vs and granular_dem.comp so meshes, trails, and grains stay aligned. */
static inline Vector3 Motion_SampleTornadoSpine(float h01, Vector3 basePos, float heightM,
                                                float swayAmpM, Vector2 tiltXZ, float spineTime)
{
  float h = h01 < 0.0f ? 0.0f : (h01 > 1.0f ? 1.0f : h01);
  float hc = h > 0.0001f ? h : 0.0001f;
  float h13 = powf(hc, 1.3f);
  float h17 = powf(hc, 1.7f);
  float sx = (sinf(spineTime * 1.05f + h * 2.8f) * 0.72f +
              sinf(spineTime * 1.85f - h * 4.4f) * 0.28f) * swayAmpM * h13 + tiltXZ.x * h17;
  float sz = (cosf(spineTime * 0.86f + h * 2.4f + 0.7f) * 0.72f +
              cosf(spineTime * 1.55f + h * 3.8f) * 0.28f) * swayAmpM * h13 + tiltXZ.y * h17;
  return (Vector3){basePos.x + sx, basePos.y + h * heightM, basePos.z + sz};
}

static inline float Motion_TornadoFunnelRadius(float h01, float baseRadiusM, float topRadiusM)
{
  float h = h01 < 0.0f ? 0.0f : (h01 > 1.0f ? 1.0f : h01);
  float hc = h > 0.0001f ? h : 0.0001f;
  float baseSkirt = expf(-h * 10.5f) * baseRadiusM * 1.45f;
  float waist = baseRadiusM * 0.72f + (topRadiusM * 0.88f - baseRadiusM * 0.72f) * powf(hc, 1.18f);
  float crownT = (h - 0.64f) / 0.36f;
  crownT = crownT < 0.0f ? 0.0f : (crownT > 1.0f ? 1.0f : crownT);
  float crownS = crownT * crownT * (3.0f - 2.0f * crownT);
  float anvilCrown = powf(crownS, 1.85f) * topRadiusM * 0.45f;
  return waist + baseSkirt + anvilCrown;
}
/* Typed receiver boundary. Static/kinematic receivers have no dynamic response;
 * rooted receivers never capture/arrive. Tracers receive medium velocity only.
 * Field-owned flow uses explicit priority/blend; sample ordinary Wind excluding
 * Motion publication to avoid duplicate forcing. */
void MotionFields_SampleBody(Vector3 position, Vector3 velocity,
    const BodyPhysicalProperties *body, const MediumProperties *medium,
    const ReceiverConstraints *constraints, float dt, unsigned int mask,
    MotionReceiver *receiver, FieldSample *sample);
/* Typed fields can sample within the last registry update: timeOffsetSec is
 * in [-lastUpdateDt,0]. dt drives implicit controllers; 0 queries raw forces.
 * Legacy captured-guide adapters retain their frame-time semantics. */
/* World-space spatial fields only; skips legacy capture, guides and callbacks.
 * NULL receiver disables formation-offset capture. Same offset contract below. */
void MotionFields_SampleSpatialBodyAtOffset(Vector3 position, Vector3 velocity,
    const BodyPhysicalProperties *body, const MediumProperties *medium,
    const ReceiverConstraints *constraints, float dt, float timeOffset,
    unsigned int mask, MotionReceiver *receiver, FieldSample *out);
void MotionFields_SampleBodyAtOffset(Vector3 position, Vector3 velocity,
    const BodyPhysicalProperties *body, const MediumProperties *medium,
    const ReceiverConstraints *constraints, float dt, float timeOffsetSec,
    unsigned int mask, MotionReceiver *receiver, FieldSample *sample);
/* Stateless external sampling, excluding guide controllers/capture and legacy
 * Newton adapters. Free-body material integration can always call this even
 * when receiver capture into a guide is disabled. */
void MotionFields_SampleExternalBody(Vector3 position, Vector3 velocity,
    const BodyPhysicalProperties *body, const MediumProperties *medium,
    const ReceiverConstraints *constraints, unsigned int mask, FieldSample *sample);
/* Stateless integration counterpart: positive dt makes typed controllers
 * implicit without acquiring a formation lane or legacy guide. */
void MotionFields_SampleExternalBodyStep(Vector3 position, Vector3 velocity,
    const BodyPhysicalProperties *body, const MediumProperties *medium,
    const ReceiverConstraints *constraints, float dt, unsigned int mask,
    FieldSample *sample);
void MotionFields_Reset(void);
/* Called once per simulation frame by VFX_Compose_Update, before receivers. */
void MotionFields_Update(float dt);
MotionFieldHandle MotionFields_CreateGuide(const MotionGuideDesc *desc);
MotionFieldHandle MotionFields_CreateTarget(const MotionTargetDesc *desc);
bool MotionFields_IsAlive(MotionFieldHandle handle);
void MotionFields_Stop(MotionFieldHandle handle);
int MotionFields_GetGuideCount(void);
int MotionFields_GetTargetCount(void);
/* Mass must be finite and positive; dt is the receiver substep (0 for raw
 * queries). Spring/damper uses implicit damping for timestep stability. Field
 * query usable by any CPU body; receiver may be NULL for spatial force
 * sampling without capture or arrival state. */
void MotionFields_Sample(Vector3 position, Vector3 velocity, float massKg,
                         float dt, unsigned int mask, MotionReceiver *receiver,
                         MotionFieldSample *sample);
/* Rooted receivers query the same Newton fields without capture, lanes,
 * arrival callbacks or lifetime actions. All overlapping guides compose;
 * anchoring/restoring springs belong to the receiving object's material. */
void MotionFields_SampleAnchored(Vector3 position, Vector3 velocity,
                                 float massKg, float dt, unsigned int mask,
                                 MotionFieldSample *sample);
/* Conservative world AABB of live guide domains and target spheres. Returns
 * false and zero bounds when empty. Use before expensive spatial queries. */
bool MotionFields_GetAnchoredBounds(unsigned int mask, Vector3 *minimum,
                                    Vector3 *maximum);
/* After integration. Returns action only on first actual swept arrival;
 * fields/callback trigger once per guide, actions remain per receiver. */
MotionArrivalMode MotionFields_AdvanceReceiver(MotionReceiver *receiver,
                                               Vector3 previous,
                                               Vector3 current,
                                               Vector3 velocity);
bool MotionFields_GetArrival(MotionFieldHandle guide,
                             MotionArrivalProfile *out);
/* Live typed PATH_TUBE only. Cached world frame; borrowed path remains valid
 * until the next registry mutation. Destroyed/reused handles fail closed. */
bool MotionFields_GetPathTransport(MotionFieldHandle field,
                                  MotionPathTransportSnapshot *snapshot);
/* Formation/emission are independent: caller can seed source-sampled offsets
 * on an explicitly selected guide before its first spatial query. */
bool MotionFields_Capture(MotionFieldHandle guide, Vector3 position,
                          MotionReceiver *receiver);

/* Compact fog-carving descriptor exported by active pressure waves, directional
 * waves, wakes, and vortex eyes so Environment/VolumetricFog can carve mist
 * without calling MotionFields_Sample per raymarch step. */
typedef struct MotionFogCarverDesc {
  int shape;              /* 0=sphere, 1=capsule, 2=box, 3=directional_wave */
  Vector3 start;          /* center or capsule start or wave origin */
  Vector3 end;            /* capsule end, box halfExtents, or wave axis */
  float radius;           /* sphere/capsule radius or wave halfWidth */
  float strength;         /* [0..1] density reduction */
  float softness;         /* [0.05..1] edge softness */
  float rimCompression;   /* [0..2] rim density compression */
  float rimWidth;         /* meters */
  float waveFrontDist;    /* directional wave front distance */
  float waveStartRadius;  /* directional wave start radius */
  float waveEndRadius;    /* directional wave end radius */
} MotionFogCarverDesc;

int MotionFields_CollectFogCarvers(MotionFogCarverDesc *out, int maxCount);
#endif
