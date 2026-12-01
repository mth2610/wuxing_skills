#ifndef CORE_MOTION_GPU_H
#define CORE_MOTION_GPU_H
#include "core/motion/motion_fields.h"
#include <string.h>
#include <stddef.h>
/* Versioned sidecar ABI; the existing 144-byte render particle ABI is unchanged.
 * Every member occupies complete std430 vec4/uvec4 lanes. Handles stay uint32. */
#define MOTION_GPU_ABI_VERSION 1
/* Reserved flag: halfExtents = speed, halfWidth, decayDistance, peakForceN.
 * No ordinary laws are packed, so older evaluators safely ignore the wave. */
#define MOTION_GPU_FLAG_PRESSURE_WAVE 32u
#define MOTION_GPU_FLAG_TOROIDAL 64u
#define MOTION_GPU_FLAG_DIRECTIONAL_WAVE 128u
#define MOTION_GPU_FLAG_WAKE 256u
#define MOTION_GPU_FLAG_MULTISCALE_FLOW 512u
#define MOTION_GPU_FLAG_TERRAIN_WAVE 1024u
#define MOTION_GPU_FLAG_THERMAL_PLUME 2048u
#define MOTION_GPU_FLAG_OBSTACLES 4096u
/* Special primitives only: trajectory.xyz=center, normals.xyz=inverse radii;
 * flowParams.xyz=count, shadow, deflection; flowAxis.w=skin. */
typedef char MotionGpuObstacleCapacity[(MOTION_MAX_FIELD_OBSTACLES<=MOTION_PATH_MAX_POINTS)?1:-1];
typedef char MotionGpuTerrainCapacity[(MOTION_TERRAIN_WAVE_GRID_SIZE*MOTION_TERRAIN_WAVE_GRID_SIZE==4*MOTION_PATH_MAX_POINTS)?1:-1];
/* Extended records reuse reserved vec4 lanes; see motion_fields.c/GLSL. */
typedef char MotionGpuWakeCapacity[(MOTION_WAKE_MAX_SAMPLES==MOTION_PATH_MAX_POINTS)?1:-1];
#define MOTION_GPU_MAX_FIELDS MOTION_FIELDS_MAX_TARGETS
typedef struct MotionGpuLaw {
  Vector4 forceType, accelerationMagnitude, centerStiffness, params;
  Vector4 procedural;
} MotionGpuLaw;
typedef struct MotionGpuField {
  uint32_t identity[4]; /* generation handle, shape, receiver mask, lane flags */
  Vector4 volume, halfExtents, capsuleA, capsuleB;
  Vector4 position, axisX, axisY, axisZ, frameVelocity, angularVelocity;
  Vector4 flowVelocity, flowAxis, flowParams;
  Vector4 trajectory[MOTION_PATH_MAX_POINTS]; /* xyz point, w arc distance */
  Vector4 points[MOTION_PATH_MAX_POINTS], tangents[MOTION_PATH_MAX_POINTS], normals[MOTION_PATH_MAX_POINTS];
  MotionGpuLaw laws[FIELD_MAX_FORCE_LAWS];
} MotionGpuField;
typedef struct MotionGpuScene {
  uint32_t meta[4]; /* count, ABI version, reserved, reserved */
  Vector4 zoneDirectionStrength, zoneNoise; /* global acceleration adapter */
  MotionGpuField fields[MOTION_GPU_MAX_FIELDS];
} MotionGpuScene;
typedef struct MotionGpuBody {
  uint32_t meta[4]; /* enabled, capture spatial offsets, receiver mask, reserved */
  Vector4 body0, body1, body2, body3;
  Vector4 acceleration, force;
  uint32_t laneHandles[4];
  Vector4 laneOffsets[4];
} MotionGpuBody;
typedef char MotionGpuLawLayout[(sizeof(MotionGpuLaw)==80)?1:-1];
typedef char MotionGpuFieldLayout[(sizeof(MotionGpuField)==4960)?1:-1];
typedef char MotionGpuBodyLayout[(sizeof(MotionGpuBody)==192)?1:-1];
/* Offset guards catch same-size ABI drift as well as size changes. */
typedef char MotionGpuFieldLawOffset[(offsetof(MotionGpuField,laws)==4320)?1:-1];
typedef char MotionGpuFieldPathOffset[(offsetof(MotionGpuField,trajectory)==224)?1:-1];
typedef char MotionGpuBodyLaneOffset[(offsetof(MotionGpuBody,laneOffsets)==128)?1:-1];
typedef char MotionGpuSceneFieldOffset[(offsetof(MotionGpuScene,fields)==48)?1:-1];
static inline float MotionGpu_FiniteOr(float x,float fallback) {return isfinite(x)?x:fallback;}
static inline Vector4 MotionGpu_V4(Vector3 p,float w) { return (Vector4){p.x,p.y,p.z,w}; }
static inline void MotionGpu_PackField(const FieldDesc *d,MotionFieldHandle handle,
    float age,MotionGpuField *out) {
  if (!out) return;
  memset(out,0,sizeof(*out));
  if (!d || !handle || !isfinite(age) || age<0 ||
      d->volume.shape<FIELD_SPHERE || d->volume.shape>FIELD_PATH_TUBE ||
      d->trajectory.mode<FIELD_TRAJECTORY_STATIC || d->trajectory.mode>FIELD_TRAJECTORY_PATH ||
      (d->volume.shape==FIELD_PATH_TUBE && (d->volume.path.count<2 || d->volume.path.count>MOTION_PATH_MAX_POINTS)) ||
      (d->trajectory.mode==FIELD_TRAJECTORY_PATH && (d->trajectory.path.count<2 || d->trajectory.path.count>MOTION_PATH_MAX_POINTS))) return;
  int lawCount=d->forceLawCount;
  if(lawCount<0) lawCount=0;
  if(lawCount>FIELD_MAX_FORCE_LAWS) lawCount=FIELD_MAX_FORCE_LAWS;
  int trajectoryCount=d->trajectory.mode==FIELD_TRAJECTORY_PATH?d->trajectory.path.count:0;
  int volumeCount=d->volume.shape==FIELD_PATH_TUBE?d->volume.path.count:0;
  if(trajectoryCount<0) trajectoryCount=0;
  if(volumeCount<0) volumeCount=0;
  if(trajectoryCount>MOTION_PATH_MAX_POINTS) trajectoryCount=MOTION_PATH_MAX_POINTS;
  if(volumeCount>MOTION_PATH_MAX_POINTS) volumeCount=MOTION_PATH_MAX_POINTS;
  out->identity[0]=handle;out->identity[1]=(uint32_t)d->volume.shape;
  out->identity[2]=d->receiverMask?d->receiverMask:MOTION_RECEIVER_ALL_COMPONENTS;
  out->identity[3]=(d->preserveSphereOffsets?1u:0u)|(d->preservePathLanes?2u:0u)|(d->rotatePathLanes?4u:0u);
  out->volume=(Vector4){d->volume.radiusM,d->volume.coreFraction,age,d->flow.enabled?1:0};
  out->halfExtents=MotionGpu_V4(d->volume.halfExtentsM,(float)volumeCount);
  out->capsuleA=MotionGpu_V4(d->volume.capsuleStart,d->flow.followSpeedMps);
  out->capsuleB=MotionGpu_V4(d->volume.capsuleEnd,(float)d->flow.priority);
  if (d->volume.shape == FIELD_PATH_TUBE && volumeCount > 0) {
    Vector3 minP = d->volume.path.points[0];
    Vector3 maxP = d->volume.path.points[0];
    for (int i = 1; i < volumeCount; i++) {
      const Vector3 p = d->volume.path.points[i];
      if (p.x < minP.x) minP.x = p.x;
      if (p.y < minP.y) minP.y = p.y;
      if (p.z < minP.z) minP.z = p.z;
      if (p.x > maxP.x) maxP.x = p.x;
      if (p.y > maxP.y) maxP.y = p.y;
      if (p.z > maxP.z) maxP.z = p.z;
    }
    float r = d->volume.radiusM;
    out->capsuleA = (Vector4){minP.x - r, minP.y - r, minP.z - r, d->flow.followSpeedMps};
    out->capsuleB = (Vector4){maxP.x + r, maxP.y + r, maxP.z + r, (float)d->flow.priority};
  }
  out->position=MotionGpu_V4(d->transform.position,d->trajectory.speedMps);
  out->axisX=MotionGpu_V4(d->transform.axisX,(float)trajectoryCount);
  out->axisY=MotionGpu_V4(d->transform.axisY,d->lifetime.startDelaySec);
  out->axisZ=MotionGpu_V4(d->transform.axisZ,d->lifetime.durationSec);
  out->frameVelocity=MotionGpu_V4(d->transform.frameVelocityMps,d->lifetime.attackSec);
  out->angularVelocity=MotionGpu_V4(d->transform.angularVelocityRadPerSec,d->lifetime.fadeSec);
  out->flowVelocity=MotionGpu_V4(d->flow.velocityMps,d->flow.blendWeight>0?d->flow.blendWeight:1);
  out->flowAxis=MotionGpu_V4(d->flow.axis,d->flow.addBackgroundVelocity?1:0);
  float r = d->volume.radiusM;
  if (d->volume.shape == FIELD_BOX) {
    r = d->volume.halfExtentsM.x < d->volume.halfExtentsM.y ? d->volume.halfExtentsM.x : d->volume.halfExtentsM.y;
    if (d->volume.halfExtentsM.z < r) r = d->volume.halfExtentsM.z;
  }
  float eddy = d->flow.procedural.eddyLengthM > 0.0f ? d->flow.procedural.eddyLengthM : (r * 0.25f);
  out->flowParams = (Vector4){d->flow.procedural.turbulenceSpeedMps, d->flow.procedural.swirlSpeedMps,
    eddy, (float)lawCount};
  for(int i=0;i<trajectoryCount;i++)
    out->trajectory[i]=MotionGpu_V4(d->trajectory.path.points[i],d->trajectory.path.distance[i]);
  for(int i=0;i<volumeCount;i++) {
    out->points[i]=MotionGpu_V4(d->volume.path.points[i],d->volume.path.distance[i]);
    out->tangents[i]=MotionGpu_V4(d->volume.path.tangents[i],0);
    out->normals[i]=MotionGpu_V4(d->volume.path.normals[i],0);
  }
  /* Reserved ordinary-field lanes, unused by path transport (.xyz only).
   * Older evaluators ignore the extension and render one legacy octave. */
  if (d->flow.enabled && d->flow.procedural.turbulenceSpeedMps>0.0f && MotionFlow_CurlOctaves(&d->flow.procedural)>1) {
    out->identity[3]|=MOTION_GPU_FLAG_MULTISCALE_FLOW;
    out->normals[0].w=(float)MotionFlow_CurlOctaves(&d->flow.procedural);
    out->normals[1].w=MotionFlow_CurlLacunarity(&d->flow.procedural);
    out->normals[2].w=MotionFlow_CurlPersistence(&d->flow.procedural);
  }
  for(int i=0;i<lawCount;i++) {
    const ForceLaw *l=&d->forceLaws[i];MotionGpuLaw *g=&out->laws[i];
    if(l->type==FORCE_LAW_DRAG) out->identity[3]|=8u;
    if(l->type==FORCE_LAW_PATH_GUIDE || l->type==FORCE_LAW_MOVING_GUIDE) out->identity[3]|=16u;
    g->forceType=MotionGpu_V4(l->forceNewtons,(float)l->type);
    g->accelerationMagnitude=MotionGpu_V4(l->accelerationMps2,l->magnitudeNewtons);
    g->centerStiffness=MotionGpu_V4(l->center,l->springStiffnessNPerM);
    g->params=(Vector4){l->dampingNsPerM,l->forwardForceNewtons,0,0};
    float lawEddy = l->procedural.eddyLengthM > 0.0f ? l->procedural.eddyLengthM : (r * 0.25f);
    g->procedural=(Vector4){l->procedural.turbulenceSpeedMps,l->procedural.swirlSpeedMps,lawEddy,0};
    if (l->type==FORCE_LAW_CURL_FORCE && MotionFlow_CurlOctaves(&l->procedural)>1) {
      g->procedural.w=(float)MotionFlow_CurlOctaves(&l->procedural);
      g->params.z=MotionFlow_CurlLacunarity(&l->procedural);
      g->params.w=MotionFlow_CurlPersistence(&l->procedural);
    }
  }
}
static inline MotionGpuBody MotionGpu_PackBodyForReceiver(const MotionBodyProfile *profile,
    Vector3 acceleration,Vector3 force,bool captureOffsets,float windInfluence,unsigned int receiverMask) {
  MotionBodyProfile fallback={.inverseMassKg=1,.windCouplingHz=3.5f,.windSusceptibility=windInfluence};
  const MotionBodyProfile *p=profile?profile:&fallback;
  MotionGpuBody out={0};out.meta[0]=1;out.meta[1]=captureOffsets?1:0;out.meta[2]=receiverMask?receiverMask:MOTION_RECEIVER_ALL_COMPONENTS;
  out.body0=(Vector4){p->inverseMassKg>0?p->inverseMassKg:1,p->gravityScale,p->linearDragPerSecond,p->terminalSpeedMps};
  out.body1=(Vector4){p->windAccelerationScale,p->windCouplingHz,p->windSusceptibility,p->steeringFrequencyHz};
  out.body2=(Vector4){p->aerodynamicAreaM2,p->aerodynamicDragCoefficient,p->airDensityKgM3,p->densityKgM3};
  out.body3=(Vector4){p->maxSteeringAccelMps2,0,0,0};
  /* Body profile may come directly from an emitter, not the validated registry. */
  out.body0=(Vector4){MotionGpu_FiniteOr(out.body0.x,1),MotionGpu_FiniteOr(out.body0.y,0),
      MotionGpu_FiniteOr(out.body0.z,0),MotionGpu_FiniteOr(out.body0.w,0)};
  out.body1=(Vector4){MotionGpu_FiniteOr(out.body1.x,0),MotionGpu_FiniteOr(out.body1.y,0),
      MotionGpu_FiniteOr(out.body1.z,0),MotionGpu_FiniteOr(out.body1.w,0)};
  out.body2=(Vector4){MotionGpu_FiniteOr(out.body2.x,0),MotionGpu_FiniteOr(out.body2.y,0),
      MotionGpu_FiniteOr(out.body2.z,0),MotionGpu_FiniteOr(out.body2.w,0)};
  out.body3.x=MotionGpu_FiniteOr(out.body3.x,0);
  out.acceleration=MotionGpu_V4(MotionProfile_FiniteVector(acceleration)?acceleration:(Vector3){0},0);
  out.force=MotionGpu_V4(MotionProfile_FiniteVector(force)?force:(Vector3){0},0);
  return out;
}
/* Legacy particle adapter preserves its receiver selection and defaults. */
static inline MotionGpuBody MotionGpu_PackBody(const MotionBodyProfile *profile,
    Vector3 acceleration,Vector3 force,bool captureOffsets,float windInfluence) {
  return MotionGpu_PackBodyForReceiver(profile,acceleration,force,captureOffsets,
      windInfluence,MOTION_RECEIVER_PARTICLE);
}
/* Copies only world-space spatial fields. Captured legacy guides and their
 * callbacks remain a distinct CPU contract. Upload meta + active fields. */
void MotionFields_PackGpu(MotionGpuScene *out);
#endif
