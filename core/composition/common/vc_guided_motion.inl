#ifndef VC_GUIDED_MOTION_INL
#define VC_GUIDED_MOTION_INL
/* Composition owns casts; Emitter owns births, Motion owns movement,
 * Particle/Trail own their state and geometry. */
#include "core/motion/motion_body.h"
#include "core/motion/motion_recipe.h"
#include "core/path_spline.h"
#include "core/emitter/emitter_sinks.h"
#include "core/emitter/particle_source.h"
#define VC_GUIDED_MAX_STREAMS 16
#define VC_GUIDED_MAX_STRANDS 4
typedef struct {
  bool active;
  ParticleEmitterHandle emitter;
  EmissionHandle particles;
  EmissionHandle trails[VC_GUIDED_MAX_STRANDS];
  int strandCount;
  ParticleDynamicsProfile body;
  ParticleConfig particle;
  TrailRibbonConfig ribbon[VC_GUIDED_MAX_STRANDS];
  EmissionParticleSourceAdapter source;
  EmissionParticleSink sink;
  EmissionRibbonSink trailSink;
  MotionFrameHandle frame;
  EmissionParticleSourceAdapter localSource;
  Vector3 localVelocity, frameVelocity;
  Vector3 localRibbonVelocity[VC_GUIDED_MAX_STRANDS];
  Vector3 localTailDirection[VC_GUIDED_MAX_STRANDS];
} VC_GuidedStream;
static VC_GuidedStream s_guidedStreams[VC_GUIDED_MAX_STREAMS];
static MeshAdjacency s_guidedSourceMesh;
static bool s_guidedSourceReady;
static MeshAdjacency s_guidedRingMesh;
static bool s_guidedRingReady;

static void VC_GuidedEnsureRingSource(void) {
  if (s_guidedRingReady) return;
  const int N = 32;
  memset(&s_guidedRingMesh, 0, sizeof(s_guidedRingMesh));
  s_guidedRingMesh.count = N;
  for (int i = 0; i < N; i++) {
    float ang = (float)i * (6.28318530718f / (float)N);
    s_guidedRingMesh.vertices[i] = (Vector3){ cosf(ang), 0.0f, sinf(ang) };
    s_guidedRingMesh.neighbors[i][0] = (unsigned short)((i + N - 1) % N);
    s_guidedRingMesh.neighbors[i][1] = (unsigned short)((i + 1) % N);
    s_guidedRingMesh.neighborCount[i] = 2;
  }
  s_guidedRingReady = true;
}
VFX_GuidedParticleConfig VFX_GuidedParticle_DefaultConfig(void) {
  VFX_GuidedParticleConfig c = {0};
  c.source = (Vector3){-2, 1, 0};
  c.target = (Vector3){2, 1, 0};
  c.duration = 4;
  c.count = 512;
  c.emissionRate = 0; /* Deprecated; continuous rate is derived from count/time. */
  c.formationRadius = 0.45f;
  c.particleRadius = 0.11f;
  c.massKg = 0.004f;
  c.speed = 12;
  c.drag = 2;
  c.guideRadius = 1.2f;
  c.maxForceNewtons = 0.32f;
  c.forwardForceNewtons = 0.08f;
  c.swirlSpeed = 14.4f;
  c.turbulenceSpeed = 9.6f;
  c.material = VC_MAT_LIGHTNING;
  c.densityKgM3 = 600;
  c.gravityScale = 1;
  c.guidancePreset = GUIDE_BALANCED;
  c.trailCount=8; c.trailLength=.8f; c.trailWidth=.08f; c.trailNodes=24;
  return c;
}
int VFX_GuidedParticle_GetParams(VFX_GuidedParticleConfig *c, VFX_ParamDef *out,
                                 int max) {
  if (!c || !out || max <= 0) return 0;
  int n = 0;
  const char *group = "Field";
#define GUIDE_FLOAT(label, member, lo, hi, step) \
  do { if (n < max) out[n++] = (VFX_ParamDef){.name=label, .group=group, \
    .type=VFX_PARAM_FLOAT, .valPtr=&c->member, .minFloat=lo, \
    .maxFloat=hi, .stepFloat=step}; } while (0)
  /* Override identity is fixed for a cast; changing numeric values never
   * inserts/removes rows or changes selection to another property. */
  if (!c->fieldOverride) {
    static const char * const guidanceNames[]={"Manual","Loose","Balanced","Tight"};
    const char *speedName=c->emitDuration>0?"Stream speed m/s":"Field travel speed m/s";
    if(n<max) out[n++]=(VFX_ParamDef){.name=speedName,.group=group,
      .type=VFX_PARAM_FLOAT,.valPtr=&c->speed,.minFloat=0,.maxFloat=120,.stepFloat=1.0f};
    GUIDE_FLOAT("Field radius m", guideRadius, .1f, 20, .1f);
    if(n<max) out[n++]=(VFX_ParamDef){.name="Guidance",
      .group=group,.type=VFX_PARAM_ENUM,.valPtr=&c->guidancePreset,
      .minInt=GUIDE_MANUAL,.maxInt=GUIDE_TIGHT,
      .enumNames=guidanceNames,.enumCount=4};
    if(c->guidancePreset==GUIDE_MANUAL) {
      GUIDE_FLOAT("Pull force N", maxForceNewtons, 0, 20, .05f);
      GUIDE_FLOAT("Forward force N", forwardForceNewtons, 0, 20, .05f);
    }
    /* Absolute m/s API; inspector speed edits preserve authored flow ratios.
     * Bounds grow with travel speed instead of imposing a slow-effect ceiling. */
    float flowMax=fmaxf(60,3*c->speed);
    GUIDE_FLOAT("Swirl m/s", swirlSpeed, -flowMax, flowMax, .5f);
    GUIDE_FLOAT("Turbulence m/s", turbulenceSpeed, 0, flowMax, .5f);
    if(c->guidancePreset==GUIDE_MANUAL)
      GUIDE_FLOAT("Minimum field life s", duration, .1f, 30, .5f);
  }
  group = "Emission";
  if (n < max) out[n++] = (VFX_ParamDef){.name="Particle count", .group=group,
    .type=VFX_PARAM_INT, .valPtr=&c->count, .minInt=0, .maxInt=2048};
  GUIDE_FLOAT("Emission time s", emitDuration, 0, 20, .5f);
  if (!c->emissionSource)
    GUIDE_FLOAT("Source radius m", formationRadius, 0, 10, .05f);
  if (!c->particleTemplate) {
    group = "Particle";
    GUIDE_FLOAT("Particle radius m", particleRadius, .005f, .5f, .005f);
    if(c->guidancePreset==GUIDE_MANUAL)
      GUIDE_FLOAT("Drag /s", drag, 0, 30, .25f);
    GUIDE_FLOAT("Mass kg", massKg, .000001f, 1, .0001f);
    GUIDE_FLOAT("Density kg/m3", densityKgM3, .1f, 2000, 100);
    GUIDE_FLOAT("Gravity scale", gravityScale, -2, 2, .1f);
  }
#undef GUIDE_FLOAT
  return n;
}
static float VC_GuidedEmissionRate(const VFX_GuidedParticleConfig *c) {
  return c && c->emitDuration>0 && c->count>0
      ? (float)c->count/c->emitDuration : 0;
}
static bool VC_GuidedUsesTimedEmission(const VFX_GuidedParticleConfig *c) {
  return c && c->emitDuration>0 && c->count>0;
}
static int VC_GuidedInitialBurstCount(const VFX_GuidedParticleConfig *c) {
  return c && c->emitDuration<=0 ? c->count : 0;
}
static MotionFieldRecipe VC_GuidedRecipe(const VFX_GuidedParticleConfig *c) {
  Vector3 fieldAxis = MotionVec_Sub(c->target,c->source);
  if((c->motionPattern==VFX_GUIDED_CONVERGE || c->motionPattern==VFX_GUIDED_BLAST) &&
     MotionVec_Length(fieldAxis) < 0.001f) {
    fieldAxis = (Vector3){0, 1, 0};
  }
  MotionFieldRecipe r={.kind=c->motionPattern==VFX_GUIDED_ORBIT?MOTION_RECIPE_ORBIT:
      c->motionPattern==VFX_GUIDED_AIRFLOW?MOTION_RECIPE_AIRFLOW:
      c->motionPattern==VFX_GUIDED_CONVERGE?MOTION_RECIPE_CONVERGE:
      c->motionPattern==VFX_GUIDED_BLAST?MOTION_RECIPE_BLAST:MOTION_RECIPE_MOVING_GUIDE,
    .origin=c->source,.axis=fieldAxis,
    .referenceBody={.massKg=c->massKg},.guidance=(GuidePreset)c->guidancePreset,
    .radiusM=c->guideRadius,.speedMps=c->speed,.swirlSpeedMps=c->swirlSpeed,
    .turbulenceSpeedMps=c->turbulenceSpeed,.maxForceNewtons=c->maxForceNewtons,
    .forwardForceNewtons=c->forwardForceNewtons,.receiverMask=MOTION_RECEIVER_ALL_COMPONENTS};
  ParticleDynamicsProfile referenceProfile={.densityKgM3=c->densityKgM3,.gravityScale=c->gravityScale};
  const ParticleDynamicsProfile *profile=&referenceProfile;
  if(c->particleTemplate) {
    profile=c->particleTemplate->physics.dynamics;
    r.referenceBody=profile?MotionBody_GetPhysicalProperties(profile):(BodyPhysicalProperties){.massKg=1};
  } else if(c->output==VFX_GUIDED_TRAILS && c->trailTemplate) {
    profile=&c->trailTemplate->material.body;
    r.referenceBody=MotionBody_GetPhysicalProperties(profile);
  }
  r.gravityMps2=profile?ParticleDynamics_GravityAcceleration(profile):0;
  return r;
}
static GuideTuning VC_GuidedTuning(const VFX_GuidedParticleConfig *c) {
  MotionFieldRecipe r=VC_GuidedRecipe(c);
  return MotionFieldRecipe_Tuning(&r);
}
static float VC_GuidedEstimatedTransitTime(const VFX_GuidedParticleConfig *c,
    float pathLength,bool continuous) {
  if(!c || pathLength<=0 || c->speed<=1e-5f) return 0;
  float travel=pathLength/c->speed;
  if(c->guidancePreset!=GUIDE_MANUAL)
    return travel+VC_GuidedTuning(c).settlingTimeSec;
  if(!continuous) return travel;
  float mass=c->massKg,couplingHz=c->drag;
  if(c->particleTemplate) {
    const ParticleDynamicsProfile *d=c->particleTemplate->physics.dynamics;
    if(!d) return travel;
    mass=d->inverseMassKg>0?1.0f/d->inverseMassKg:0;
    couplingHz=d->windCouplingHz;
  }
  float responseHz=fmaxf(couplingHz,0);
  if(mass>0 && c->forwardForceNewtons>0)
    responseHz+=c->forwardForceNewtons/(mass*c->speed);
  if(responseHz>1e-5f) travel+=1.0f/responseHz;
  return travel;
}
static void VC_GuidedStream_Clear(VC_GuidedStream *s) {
  Emission_Destroy(s->particles);
  for (int i = 0; i < VC_GUIDED_MAX_STRANDS; i++) {
    Emission_Destroy(s->trails[i]);
    s->trails[i] = EMISSION_HANDLE_INVALID;
  }
  ParticleManager_DestroyEmitter(s->emitter);
  s->particles = EMISSION_HANDLE_INVALID;
  s->emitter = PARTICLE_EMITTER_INVALID;
  s->active = false;
  s->strandCount = 0;
}
static bool VC_GuidedSchedule_Update(EmissionHandle *h,float dt) {
  if(!*h) return true;
  EmissionStats stats;
  if(!Emission_Step(*h,(Vector3){0},dt) || !Emission_GetStats(*h,&stats) || !stats.emitting) {
    Emission_Destroy(*h); *h=EMISSION_HANDLE_INVALID; return true;
  }
  return false;
}
static void VC_GuidedStream_ApplyFrame(VC_GuidedStream *s) {
  if(!s->frame) return;
  MotionFrameSnapshot frame;
  if(!MotionFrame_Snapshot(s->frame,s->localSource.defaultPosition,&frame) ||
      !MotionFrame_IsRigidTransform(&frame.transform)) {
    s->particle.velocity=MotionVec_Sub(s->particle.velocity,s->frameVelocity);
    s->particle.physics.velocity=s->particle.velocity;
    for (int i = 0; i < s->strandCount; i++) {
      s->ribbon[i].initialVelocity=MotionVec_Sub(s->ribbon[i].initialVelocity,s->frameVelocity);
      if(s->ribbon[i].mode==TRAIL_RIBBON_HEAD_ANCHORED && s->ribbon[i].attachment==s->frame) {
        s->ribbon[i].mode=TRAIL_RIBBON_FREE; s->ribbon[i].attachment=0;
      }
    }
    s->frame=0; return;
  }
  s->source=s->localSource;
  s->source.defaultPosition=MotionFrame_TransformPoint(frame.current,s->localSource.defaultPosition);
  s->source.source.point=MotionFrame_TransformPoint(frame.current,s->localSource.source.point);
  Matrix local=s->localSource.source.transform;
  if(local.m0==0 && local.m1==0 && local.m2==0 && local.m3==0 &&
      local.m4==0 && local.m5==0 && local.m6==0 && local.m7==0 &&
      local.m8==0 && local.m9==0 && local.m10==0 && local.m11==0 &&
      local.m12==0 && local.m13==0 && local.m14==0 && local.m15==0)
    local=(Matrix){.m0=1,.m5=1,.m10=1,.m15=1};
  s->source.source.transform=MatrixMultiply(local,frame.current);
  s->frameVelocity=frame.velocity;
  s->particle.velocity=MotionVec_Add(FieldTransform_Vector(&frame.transform,s->localVelocity),frame.velocity);
  s->particle.physics.velocity=s->particle.velocity;
  for (int i = 0; i < s->strandCount; i++) {
    s->ribbon[i].initialVelocity=MotionVec_Add(FieldTransform_Vector(&frame.transform,s->localRibbonVelocity[i]),frame.velocity);
    s->ribbon[i].tailDirection=FieldTransform_Vector(&frame.transform,s->localTailDirection[i]);
  }
}
static void VC_GuidedMotion_Update(float dt) {
  if(!isfinite(dt) || dt<=0) return;
  for(int i=0;i<VC_GUIDED_MAX_STREAMS;i++) {
    VC_GuidedStream *s=&s_guidedStreams[i];
    if(!s->active) continue;
    VC_GuidedStream_ApplyFrame(s);
    bool particlesDone=VC_GuidedSchedule_Update(&s->particles,dt);
    bool trailsDone=true;
    for (int str = 0; str < s->strandCount; str++) {
      if (!VC_GuidedSchedule_Update(&s->trails[str], dt)) {
        trailsDone = false;
      }
    }
    if(particlesDone && trailsDone) VC_GuidedStream_Clear(s);
  }
}
static bool VC_GuidedSettingsValid(const VFX_GuidedParticleConfig *c) {
  if (!c || !Field_FiniteVector(c->source) || c->count < 0 || c->count > 2048 ||
      c->guidancePreset<GUIDE_MANUAL || c->guidancePreset>GUIDE_TIGHT ||
      !isfinite(c->emitDuration) || c->emitDuration < 0)
    return false;
  if(c->emitDuration>0 && c->count>0 &&
     (!isfinite(VC_GuidedEmissionRate(c)) || VC_GuidedEmissionRate(c)<=0)) return false;
  if (!c->fieldOverride && (!Field_FiniteVector(c->target) ||
      !isfinite(c->speed) || c->speed < 0 || !isfinite(c->duration) || c->duration <= 0 ||
      !isfinite(c->guideRadius) || c->guideRadius <= 0 ||
      (c->guidancePreset==GUIDE_MANUAL && (!isfinite(c->maxForceNewtons) || c->maxForceNewtons < 0 ||
      !isfinite(c->forwardForceNewtons) || c->forwardForceNewtons < 0)) ||
      !isfinite(c->swirlSpeed) || !isfinite(c->turbulenceSpeed) || c->turbulenceSpeed < 0))
    return false;
  bool emitting = c->count > 0;
  if (emitting && (c->renderMode < PARTICLE_RENDER_BILLBOARD ||
      c->renderMode > PARTICLE_RENDER_SURFACE_INPUT ||
      (!c->emissionSource && (!isfinite(c->formationRadius) || c->formationRadius < 0)) ||
      (!c->particleTemplate && (!isfinite(c->particleRadius) || c->particleRadius <= 0 ||
        !isfinite(c->massKg) || c->massKg <= 0 || !isfinite(c->densityKgM3) || c->densityKgM3 <= 0 ||
        (c->guidancePreset==GUIDE_MANUAL && (!isfinite(c->drag) || c->drag < 0)) || !isfinite(c->gravityScale) ||
        c->gravityScale < -2 || c->gravityScale > 2)))) return false;
  return true;
}
static bool VC_GuidedBuildField(const VFX_GuidedParticleConfig *c, FieldDesc *field) {
  if(c->fieldOverride) { *field=*c->fieldOverride; return true; }
  MotionFieldRecipe r=VC_GuidedRecipe(c);
  bool continuous=c->emitDuration>0,automatic=c->guidancePreset!=GUIDE_MANUAL;
  bool hasTrails=c->output!=VFX_GUIDED_PARTICLES && c->trailCount>0;
  bool pathTransport=continuous || hasTrails;
  Vector3 delta=MotionVec_Sub(c->target,c->source);
  float len=MotionVec_Length(delta),pathLength=0;
  MotionPath path;
  if(c->motionPattern==VFX_GUIDED_ROUTE && len>.001f) {
    /* Visible lateral bow and lift in a stable orthonormal frame. The path
     * remains valid for vertical casts; fieldOverride keeps caller paths exact. */
    Vector3 tangent=MotionVec_Scale(delta,1/len);
    Vector3 side=MotionVec_Cross((Vector3){0,1,0},tangent);
    if(MotionVec_Length(side)<.1f) side=MotionVec_Cross((Vector3){1,0,0},tangent);
    side=MotionVec_Normalize(side);
    Vector3 lift=MotionVec_Cross(tangent,side);
    Vector3 bow=MotionVec_Add(MotionVec_Scale(side,len*.45f),
                             MotionVec_Scale(lift,len*.18f));
    Vector3 a=MotionVec_Add(MotionVec_Scale(delta,.28f),bow);
    Vector3 b=MotionVec_Add(MotionVec_Scale(delta,.72f),bow);
    Vector3 points[33];
    for (int i=0; i<33; i++)
      points[i] = GetBezierPoint((Vector3){0}, a, b, delta, (float)i/32);
    if (!MotionPath_Build(&path, points, 33)) return false;
    pathLength=path.length; r.path=&path;
    if(pathTransport) r.kind=MOTION_RECIPE_PATH_STREAM;
  }
  float fadeSec=fminf(.3f,c->duration*.1f);
  float tailTravel=hasTrails && pathLength>0 && c->speed>1e-5f
      ?(c->trailTemplate?c->trailTemplate->lengthM:c->trailLength)/c->speed:0;
  float requiredLife=(continuous?c->emitDuration:0)+
      VC_GuidedEstimatedTransitTime(c,pathLength,pathTransport)+tailTravel+fadeSec;
  if(!isfinite(requiredLife)) return false;
  r.durationSec=automatic && pathLength>0 && c->speed>1e-5f?requiredLife:
      fmaxf(c->duration,requiredLife);
  r.attackSec=fminf(.1f,c->duration*.1f); r.fadeSec=fadeSec;
  return MotionFieldRecipe_Build(&r,field);
}
static ParticleDynamicsProfile VC_GuidedBody(const VFX_GuidedParticleConfig *c) {
  if(c->guidancePreset!=GUIDE_MANUAL) {
    BodyPhysicalProperties b=BodyPhysicalProperties_Sphere(c->massKg,c->densityKgM3,.47f);
    return (ParticleDynamicsProfile){.inverseMassKg=1/c->massKg,
      .densityKgM3=c->densityKgM3,.gravityScale=c->gravityScale,
      .windSusceptibility=1,.aerodynamicAreaM2=b.projectedAreaM2,
      .aerodynamicDragCoefficient=b.dragCoefficient};
  }
  /* The simple control is a linear response to relative airflow. A template
   * can instead supply mass/area/Cd quadratic aerodynamics without stacking. */
  return (ParticleDynamicsProfile){.inverseMassKg=1/c->massKg,
      .densityKgM3=c->densityKgM3, .gravityScale=c->gravityScale,
      .windSusceptibility=1, .windCouplingHz=c->drag};
}
VFX_GuidedMotionConfig VFX_GuidedMotion_DefaultConfig(void) {
  VFX_GuidedMotionConfig c=VFX_GuidedParticle_DefaultConfig();
  c.output=VFX_GUIDED_BOTH;
  c.trailMotion=VFX_GUIDED_TRAIL_MOTION_GUIDED;
  return c;
}
int VFX_GuidedMotion_GetParams(VFX_GuidedMotionConfig *c,VFX_ParamDef *out,int max) {
  if(!c || !out || max<=0) return 0;
  static const char *const outputNames[]={"Particles","Trails","Particles + trails"};
  static const char *const patternNames[]={"Route","Orbit","Airflow","Converge","Blast"};
  static const char *const trailMotionNames[]={"Physical field","Smooth spline","Guided field"};
  static const char *const particleStyleNames[]={
      "Plain",
      "Flame Tongue (Shader)",
      "Flame Puff (Shader)",
      "Fire Roil (8x8 Flipbook)",
      "Fire Tongue (8x8 Flipbook)",
      "Fireball (8x8 Flipbook)",
      "Ember Sparks (Stretched)",
      "Plasma Wisps (8x8 Flipbook)",
      "Dense Smoke (8x8 Flipbook)",
      "Dust Cloud (Shader)"
  };
  static const char *const sourceShapeNames[]={"Sphere","Ring"};
  bool splineOnly=c->output==VFX_GUIDED_TRAILS && c->motionPattern==VFX_GUIDED_ROUTE &&
    c->trailMotion==VFX_GUIDED_TRAIL_MOTION_SPLINE && !c->trailTemplate && !c->trailAttachment;
  static const char *const styleNames[] = {
      "Plain",
      "Energy Silk",
      "Smoke Wisp (Yen Vu)",
      "Blade / Kiem Khi",
      "Water Stream",
      "Sword Comet (Phi Kiem)",
      "Celestial Silk (Tien Doi)",
      "Wood Spiral (Linh Toan)",
      "Lightning (Loi Dien)",
      "Fire Jet (Hoa Diem)",
      "Dragon Qi (Long Khi)",
      "Ink Brush (Mac Tich)",
      "Talisman Runes (Phu Van)",
      "Ice Shard (Han Bang)",
      "Wind Blade (Phong Nhan)",
      "Cross Beam (Thap Tu)",
      "Demonic Smoke (Ma Khi)",
      "Taiji (Thai Cuc)",
      "Galaxy Nebula (Tinh Ha)",
      "Wisp",
      "Backdrop",
      "Magic Plume"
  };
  int n=0;
  out[n++]=(VFX_ParamDef){.name="Output",.group="Emission",.type=VFX_PARAM_ENUM,
    .valPtr=&c->output,.minInt=VFX_GUIDED_PARTICLES,.maxInt=VFX_GUIDED_BOTH,
    .enumNames=outputNames,.enumCount=3};
  if(!c->fieldOverride && n<max) out[n++]=(VFX_ParamDef){.name="Motion",.group="Field",
    .type=VFX_PARAM_ENUM,.valPtr=&c->motionPattern,.minInt=VFX_GUIDED_ROUTE,.maxInt=VFX_GUIDED_BLAST,
    .enumNames=patternNames,.enumCount=5};
  VFX_ParamDef base[32];
  int count=VFX_GuidedParticle_GetParams(c,base,32);
  for(int i=0;i<count && n<max;i++) {
    if(splineOnly && (base[i].valPtr==&c->guidancePreset || base[i].valPtr==&c->maxForceNewtons ||
       base[i].valPtr==&c->forwardForceNewtons || base[i].valPtr==&c->swirlSpeed ||
       base[i].valPtr==&c->turbulenceSpeed || base[i].valPtr==&c->guideRadius ||
       base[i].valPtr==&c->massKg || base[i].valPtr==&c->densityKgM3 ||
       base[i].valPtr==&c->gravityScale || base[i].valPtr==&c->drag)) continue;
    if(c->output==VFX_GUIDED_TRAILS && c->motionPattern==VFX_GUIDED_ROUTE &&
       c->trailMotion==VFX_GUIDED_TRAIL_MOTION_GUIDED && !c->trailTemplate && !c->trailAttachment &&
       (base[i].valPtr==&c->forwardForceNewtons || base[i].valPtr==&c->drag)) continue;
    bool particleRow=base[i].valPtr==&c->count || base[i].valPtr==&c->particleRadius;
    if(c->output==VFX_GUIDED_TRAILS && particleRow) continue;
    if(c->motionPattern==VFX_GUIDED_ORBIT && base[i].valPtr==&c->speed) continue;
    if(c->motionPattern==VFX_GUIDED_AIRFLOW && (base[i].valPtr==&c->guidancePreset ||
        base[i].valPtr==&c->maxForceNewtons || base[i].valPtr==&c->forwardForceNewtons)) continue;
    if(c->motionPattern==VFX_GUIDED_AIRFLOW && base[i].valPtr==&c->speed) base[i].name="Air speed m/s";
    if((c->motionPattern==VFX_GUIDED_CONVERGE || c->motionPattern==VFX_GUIDED_BLAST) && base[i].valPtr==&c->speed) base[i].name="Launch speed m/s";
    if(!strcmp(base[i].group,"Particle") && base[i].valPtr!=&c->particleRadius) base[i].group="Body";
    out[n++]=base[i];
  }
  if(!c->fieldOverride && c->motionPattern!=VFX_GUIDED_ROUTE &&
      c->guidancePreset!=GUIDE_MANUAL && n<max)
    out[n++]=(VFX_ParamDef){.name="Field life s",.group="Field",.type=VFX_PARAM_FLOAT,
      .valPtr=&c->duration,.minFloat=.1f,.maxFloat=30,.stepFloat=.5f};
  if(c->motionPattern==VFX_GUIDED_CONVERGE && n<max)
    out[n++]=(VFX_ParamDef){.name="Despawn at center",.group="Field",.type=VFX_PARAM_BOOL,
      .valPtr=&c->despawnAtCenter,.minInt=0,.maxInt=1};
  if(!c->emissionSource && n<max)
    out[n++]=(VFX_ParamDef){.name="Source shape",.group="Emission",.type=VFX_PARAM_ENUM,
      .valPtr=&c->emissionShape,.minInt=VFX_GUIDED_SOURCE_SPHERE,.maxInt=VFX_GUIDED_SOURCE_SHAPE_COUNT-1,
      .enumNames=sourceShapeNames,.enumCount=VFX_GUIDED_SOURCE_SHAPE_COUNT};
  if(c->output!=VFX_GUIDED_TRAILS && !c->particleTemplate && n<max)
    out[n++]=(VFX_ParamDef){.name="Particle style",.group="Particle",.type=VFX_PARAM_ENUM,
      .valPtr=&c->particleStyle,.minInt=VFX_GUIDED_PARTICLE_PLAIN,.maxInt=VFX_GUIDED_PARTICLE_STYLE_COUNT-1,
      .enumNames=particleStyleNames,.enumCount=VFX_GUIDED_PARTICLE_STYLE_COUNT};
  if(n<max)
    out[n++]=(VFX_ParamDef){.name="Particle life s",.group="Emission",.type=VFX_PARAM_FLOAT,
      .valPtr=&c->particleLifetime,.minFloat=0.0f,.maxFloat=10.0f,.stepFloat=0.05f};
#define GUIDED_TRAIL_PARAM(label,member,typeValue,lo,hi,step) \
  do {if(n<max) out[n++]=(VFX_ParamDef){.name=label,.group="Trail", \
    .type=typeValue,.valPtr=&c->member,.minFloat=lo,.maxFloat=hi,.stepFloat=step, \
    .minInt=(int)(lo),.maxInt=(int)(hi)};} while(0)
  if(c->output!=VFX_GUIDED_PARTICLES) {
    GUIDED_TRAIL_PARAM("Trail count",trailCount,VFX_PARAM_INT,0,64,1);
    if(!c->trailTemplate) {
      if(c->motionPattern==VFX_GUIDED_ROUTE && !c->trailAttachment && n<max)
        out[n++]=(VFX_ParamDef){.name="Trail motion",.group="Trail",.type=VFX_PARAM_ENUM,
          .valPtr=&c->trailMotion,.minInt=0,.maxInt=2,.enumNames=trailMotionNames,.enumCount=3};
      if(n<max) out[n++]=(VFX_ParamDef){.name="Trail style",.group="Trail",.type=VFX_PARAM_ENUM,
        .valPtr=&c->trailStyle,.minInt=VFX_GUIDED_TRAIL_PLAIN,.maxInt=VFX_GUIDED_TRAIL_STYLE_COUNT - 1,
        .enumNames=styleNames,.enumCount=VFX_GUIDED_TRAIL_STYLE_COUNT};
      static const char * const alignNames[]={"Auto","Radial","Surface","Custom"};
      if(n<max) out[n++]=(VFX_ParamDef){.name="Trail align",.group="Trail",.type=VFX_PARAM_ENUM,
        .valPtr=&c->trailAlign,.minInt=0,.maxInt=3,.enumNames=alignNames,.enumCount=4};
      if(c->trailAlign==VFX_GUIDED_TRAIL_ALIGN_CUSTOM) {
        GUIDED_TRAIL_PARAM("Spine pitch deg",trailAlignAngleDeg,VFX_PARAM_FLOAT,0,180,5.0f);
        GUIDED_TRAIL_PARAM("Velocity pitch deg",trailVelocityAngleDeg,VFX_PARAM_FLOAT,0,180,5.0f);
      }
      GUIDED_TRAIL_PARAM("Trail length m",trailLength,VFX_PARAM_FLOAT,.05f,12,.1f);
      GUIDED_TRAIL_PARAM("Trail width m",trailWidth,VFX_PARAM_FLOAT,.005f,1.5f,.01f);
      GUIDED_TRAIL_PARAM("Trail nodes",trailNodes,VFX_PARAM_INT,2,64,1);
    }
  }
#undef GUIDED_TRAIL_PARAM
  return n;
}
static bool VC_GuidedMotion_Valid(const VFX_GuidedMotionConfig *c) {
  if(!c || c->output<VFX_GUIDED_PARTICLES || c->output>VFX_GUIDED_BOTH ||
      c->motionPattern<VFX_GUIDED_ROUTE || c->motionPattern>VFX_GUIDED_BLAST ||
      !isfinite(c->particleLifetime) || c->particleLifetime<0) return false;
  if(!c->emissionSource && (c->emissionShape<VFX_GUIDED_SOURCE_SPHERE ||
      c->emissionShape>=VFX_GUIDED_SOURCE_SHAPE_COUNT)) return false;
  if(c->output!=VFX_GUIDED_TRAILS && !c->particleTemplate &&
      (c->particleStyle<VFX_GUIDED_PARTICLE_PLAIN ||
       c->particleStyle>=VFX_GUIDED_PARTICLE_STYLE_COUNT)) return false;
  VFX_GuidedParticleConfig check=*c;
  if(c->output==VFX_GUIDED_TRAILS) {
    check.count=c->trailCount; check.particleRadius=1; check.renderMode=PARTICLE_RENDER_BILLBOARD;
  }
  if(!VC_GuidedSettingsValid(&check)) return false;
  if(c->output!=VFX_GUIDED_PARTICLES && (c->trailCount<0 || c->trailCount>64 ||
      (!c->trailTemplate && (c->trailMotion<VFX_GUIDED_TRAIL_MOTION_FIELD ||
       c->trailMotion>VFX_GUIDED_TRAIL_MOTION_GUIDED || c->trailStyle<VFX_GUIDED_TRAIL_PLAIN ||
       c->trailStyle>=VFX_GUIDED_TRAIL_STYLE_COUNT || !isfinite(c->trailLength) || c->trailLength<=0 ||
       !isfinite(c->trailWidth) || c->trailWidth<=0 || c->trailNodes<2 ||
       c->trailNodes>TRAIL_RIBBON_MAX_NODES)))) return false;
  return true;
}
MotionFieldHandle VFX_ComposeGuidedMotionEx(const VFX_GuidedMotionConfig *c) {
  if(c && c->surfaceStreamOut) *c->surfaceStreamOut=(ParticleRenderStream){0};
  if(!VC_GuidedMotion_Valid(c)) return MOTION_FIELD_INVALID;
  int particles=c->output==VFX_GUIDED_TRAILS?0:
    (c->emitDuration>0?c->count:VC_GuidedInitialBurstCount(c));
  int trails=c->output==VFX_GUIDED_PARTICLES?0:c->trailCount;
  VC_GuidedStream *s=NULL;
  if(particles || trails) {
    for(int i=0;i<VC_GUIDED_MAX_STREAMS;i++) if(!s_guidedStreams[i].active) {s=&s_guidedStreams[i];break;}
    if(!s) return MOTION_FIELD_INVALID;
  }
  FieldDesc field;
  if(!VC_GuidedBuildField(c,&field)) return MOTION_FIELD_INVALID;
  MotionFieldHandle h=MotionFields_CreateField(&field);
  if(!h) return h;
  if(c->frame && !MotionFields_BindFrame(h,c->frame,&field.transform)) {
    MotionFields_Stop(h); return MOTION_FIELD_INVALID;
  }
  if(!s) return h;
  *s=(VC_GuidedStream){.active=true,.emitter=PARTICLE_EMITTER_INVALID};
  if(!c->emissionSource && c->formationRadius>0) {
    if (c->emissionShape == VFX_GUIDED_SOURCE_RING) {
      VC_GuidedEnsureRingSource();
    } else if (!s_guidedSourceReady) {
      Mesh mesh=GenMeshSphere(1,16,10);
      MeshAdjacency_Build(&s_guidedSourceMesh,mesh); UnloadMesh(mesh);
      s_guidedSourceReady=true;
    }
  }
  s->source.source=c->emissionSource?*c->emissionSource:c->formationRadius==0
    ?(ParticleEmissionSource){.type=PARTICLE_SOURCE_POINT,.point=c->source}
    :(c->emissionShape == VFX_GUIDED_SOURCE_RING)
      ?(ParticleEmissionSource){
        .type=PARTICLE_SOURCE_MESH_EDGE,.mesh=&s_guidedRingMesh,
        .transform=MatrixMultiply(MatrixScale(c->formationRadius,1.0f,c->formationRadius),
          MatrixTranslate(c->source.x,c->source.y,c->source.z))}
      :(ParticleEmissionSource){
        .type=PARTICLE_SOURCE_MESH_EDGE,.mesh=&s_guidedSourceMesh,
        .transform=MatrixMultiply(MatrixScale(c->formationRadius,c->formationRadius,c->formationRadius),
          MatrixTranslate(c->source.x,c->source.y,c->source.z))};
  s->source.defaultPosition=c->particleTemplate?c->particleTemplate->position:c->source;
  s->body=c->particleTemplate
    ?(c->particleTemplate->physics.dynamics?*c->particleTemplate->physics.dynamics:(ParticleDynamicsProfile){0})
    :VC_GuidedBody(c);
  const VFX_ElementMaterial *material=VFX_Material(c->material);
  float bodyLifetime=field.lifetime.startDelaySec+field.lifetime.durationSec;
  if(c->despawnAtCenter && c->motionPattern==VFX_GUIDED_CONVERGE) {
    float R = c->formationRadius > 0.05f ? c->formationRadius : c->guideRadius;
    float vEff = c->speed;
    /* Inward acceleration from pull force: a = F / m */
    float pullN = (c->guidancePreset == GUIDE_MANUAL) ? c->maxForceNewtons : VC_GuidedTuning(c).maxForceNewtons;
    float mass = c->massKg > 1e-5f ? c->massKg : 0.004f;
    float a = pullN / mass;
    /* If there is inward acceleration, t = (-v + sqrt(v^2 + 2*a*R)) / a; otherwise R / v */
    float tArrival = 1.0f;
    if(a > 1e-3f) {
      tArrival = (-vEff + sqrtf(vEff*vEff + 2.0f*a*R)) / a;
    } else if(vEff > 1e-3f) {
      tArrival = R / vEff;
    }
    if(tArrival > 0.05f && tArrival < bodyLifetime) {
      bodyLifetime = tArrival;
    }
  }
  if(c->particleLifetime > 0.0f && c->particleLifetime < bodyLifetime) {
    bodyLifetime = c->particleLifetime;
  }
  s->particle=c->particleTemplate?*c->particleTemplate:(ParticleConfig){
    .position=c->source,.lifetime=bodyLifetime,.radius=c->particleRadius,
    .colorStart=VC_WithAlpha(material->body,220),.colorEnd=VC_WithAlpha(material->body,0),
    .render={.blendMode=VFX_BLEND_ALPHA,.unlit=1,.emissiveBoost=1.6f}};
  ParticleConfig *p=&s->particle;
  if(particles && !c->particleTemplate && c->particleStyle!=VFX_GUIDED_PARTICLE_PLAIN) {
    if(!VFX_GuidedParticleApplyStyle(p,(VFX_GuidedParticleStyle)c->particleStyle,c->material)) goto fail;
  }
  ParticleConfig_Unify(p);
  if(c->particleTemplate) s->source.defaultPosition=p->position;
  p->physics.receiveMotionFields=true; p->physics.spatialMotionOnly=true;
  p->physics.initialGuide=0;
  if(!c->particleTemplate || p->physics.dynamics) p->physics.dynamics=&s->body;
  static const TrailPresetId styles[VFX_GUIDED_TRAIL_STYLE_COUNT] = {
    TRAIL_PRESET_MAIN,         /* 0: Plain, unused */
    TRAIL_PRESET_ENERGY,       /* 1: Energy Silk */
    TRAIL_PRESET_SMOKE,        /* 2: Smoke Wisp */
    TRAIL_PRESET_BLADE,        /* 3: Blade / Kiem Khi */
    TRAIL_PRESET_WATER,        /* 4: Water Stream */
    TRAIL_PRESET_SWORD_COMET,  /* 5: Phi Kiem */
    TRAIL_PRESET_SILK,         /* 6: Tien Doi */
    TRAIL_PRESET_WOOD_SPIRAL,  /* 7: Linh Toan */
    TRAIL_PRESET_LIGHTNING,    /* 8: Loi Dien */
    TRAIL_PRESET_FIRE_JET,     /* 9: Hoa Diem */
    TRAIL_PRESET_DRAGON,       /* 10: Long Khi */
    TRAIL_PRESET_INK,          /* 11: Mac Tich */
    TRAIL_PRESET_TALISMAN,     /* 12: Phu Van */
    TRAIL_PRESET_ICE_SHARD,    /* 13: Han Bang */
    TRAIL_PRESET_WIND_BLADE,   /* 14: Phong Nhan */
    TRAIL_PRESET_CROSS_BEAM,   /* 15: Thap Tu */
    TRAIL_PRESET_DEMONIC,      /* 16: Ma Khi */
    TRAIL_PRESET_TAIJI,        /* 17: Thai Cuc */
    TRAIL_PRESET_GALAXY,       /* 18: Tinh Ha */
    TRAIL_PRESET_WISP,         /* 19: Wisp */
    TRAIL_PRESET_BACKDROP,     /* 20: Backdrop */
    TRAIL_PRESET_MAGIC         /* 21: Magic Plume */
  };
  int strandCount = 1;
  if (trails && !c->trailTemplate && c->trailStyle != VFX_GUIDED_TRAIL_PLAIN) {
    strandCount = VFX_TrailPresetStrandCount(styles[c->trailStyle]);
    if (strandCount < 1) strandCount = 1;
    if (strandCount > VC_GUIDED_MAX_STRANDS) strandCount = VC_GUIDED_MAX_STRANDS;
  }
  s->strandCount = strandCount;
  for (int str = 0; str < s->strandCount; str++) {
    s->ribbon[str] = c->trailTemplate ? *c->trailTemplate : TrailRibbon_Default();
    if (!c->trailTemplate) {
      s->ribbon[str].nodeCount = c->trailNodes;
      s->ribbon[str].lengthM = c->trailLength;
      s->ribbon[str].widthM = c->trailWidth;
      s->ribbon[str].lifetimeSec = bodyLifetime;
      s->ribbon[str].color = VC_WithAlpha(material->body, 180);
      s->ribbon[str].material.body = s->body;
      if (trails && c->trailStyle != VFX_GUIDED_TRAIL_PLAIN) {
        if (!VFX_TrailRibbonApplyStrandPreset(&s->ribbon[str], styles[c->trailStyle], str, c->material)) goto fail;
      }
      s->ribbon[str].mode = c->trailAttachment ? TRAIL_RIBBON_HEAD_ANCHORED : TRAIL_RIBBON_FREE;
      s->ribbon[str].attachment = c->trailAttachment;
      if (c->trailMotion != VFX_GUIDED_TRAIL_MOTION_FIELD && !c->trailAttachment &&
          c->motionPattern == VFX_GUIDED_ROUTE && field.volume.shape == FIELD_PATH_TUBE)
        s->ribbon[str].pathTransport = (MotionPathTransport){.field = h,
          .speedMps = c->fieldOverride ? field.flow.followSpeedMps : c->speed,
          .respondToField = c->trailMotion == VFX_GUIDED_TRAIL_MOTION_GUIDED, .captureBirthLane = true};
      Vector3 delta = MotionVec_Sub(c->source, c->target);
      /* Trail nodes start behind the local route tangent, not the A-to-B chord.
       * The shared frame below rotates both births and this direction once. */
      s->ribbon[str].tailDirection = field.volume.shape == FIELD_PATH_TUBE
          ? MotionVec_Scale(FieldTransform_Vector(&field.transform, MotionVec_Normalize(MotionVec_Sub(field.volume.path.points[1], field.volume.path.points[0]))), -1)
          : MotionVec_Length(delta) > .001f ? MotionVec_Normalize(delta) : (Vector3){0, -1, 0};
    }
    s->localRibbonVelocity[str] = s->ribbon[str].initialVelocity;
    s->localTailDirection[str] = s->ribbon[str].tailDirection;
  }
  s->frame = c->frame; s->localSource = s->source; s->localVelocity = p->velocity;
  VC_GuidedStream_ApplyFrame(s);
  if(particles) {
    ParticleEmitterDesc desc={.simulationPolicy=PARTICLE_SIM_AUTO,.renderMode=c->renderMode,
      .particle=*p,.debugName="Guided motion particles",
      .source={.type=PARTICLE_SOURCE_CONFIG_POSITION}};
    s->emitter=ParticleManager_CreateEmitter(&desc);
    if(s->emitter==PARTICLE_EMITTER_INVALID || ParticleManager_GetEmitterStatus(s->emitter)!=PARTICLE_EMITTER_OK) goto fail;
    float particleLaunchSpeed = 0.0f;
    if(c->motionPattern==VFX_GUIDED_CONVERGE) particleLaunchSpeed = -c->speed;
    else if(c->motionPattern==VFX_GUIDED_BLAST) particleLaunchSpeed = c->speed;
    float particleSwirl = (c->motionPattern==VFX_GUIDED_CONVERGE || c->motionPattern==VFX_GUIDED_BLAST) ? c->swirlSpeed : 0.0f;
    bool styledParticles = !c->particleTemplate && c->particleStyle != VFX_GUIDED_PARTICLE_PLAIN;
    s->sink = (EmissionParticleSink){
      .emitter = s->emitter,
      .initialSpeed = particleLaunchSpeed,
      .center = c->source,
      .swirlAxis = field.flow.axis,
      .swirlSpeed = particleSwirl,
      .randomizePhase = styledParticles,
      .rng = styledParticles ? (0x51A7F12Eu ^ (uint32_t)(c->particleStyle * 2654435761u)) : 0u
    };
  }
  EmissionConfig emission={.schedule=(VC_GuidedUsesTimedEmission(c) || (c->emitDuration>0 && trails>0))
      ?EMISSION_TIMED_COUNT:EMISSION_BURST,
    .duration=c->emitDuration,.seed=0x47554944u,.sampleSource=EmissionSource_Particle,
    .source=&s->source,.callbackBudget=2048};
  if(particles) {
    emission.kind=EMISSION_PARTICLE; emission.count=(uint32_t)particles;
    emission.sink=EmissionSink_Particle; emission.sinkUser=&s->sink; emission.spawnTemplate=p;
    s->particles=Emission_Create(&emission,(Vector3){0});
    if(!s->particles) goto fail;
  }
  if(trails) {
    float trailLaunchSpeed=c->speed;
    if(c->motionPattern==VFX_GUIDED_CONVERGE) trailLaunchSpeed=-c->speed;
    else if(c->motionPattern==VFX_GUIDED_ORBIT) trailLaunchSpeed=0.0f;
    s->trailSink=(EmissionRibbonSink){
      .trailAlign=c->trailAlign,
      .trailAlignAngleDeg=c->trailAlignAngleDeg,
      .trailVelocityAngleDeg=c->trailVelocityAngleDeg,
      .initialSpeed=trailLaunchSpeed,
      .center=c->source,
      .swirlAxis=field.flow.axis,
      .swirlSpeed=c->swirlSpeed
    };
    emission.kind=EMISSION_RIBBON; emission.count=(uint32_t)trails;
    emission.sink=EmissionSink_Ribbon; emission.sinkUser=&s->trailSink;
    for (int str = 0; str < s->strandCount; str++) {
      emission.spawnTemplate = &s->ribbon[str];
      s->trails[str] = Emission_Create(&emission, (Vector3){0});
      if(!s->trails[str]) goto fail;
    }
  }
  if(particles && c->surfaceStreamOut) ParticleManager_GetSurfaceStream(s->emitter,c->surfaceStreamOut);
  if(c->emitDuration==0) {
    VC_GuidedSchedule_Update(&s->particles,0);
    for (int str = 0; str < s->strandCount; str++) {
      VC_GuidedSchedule_Update(&s->trails[str],0);
    }
    VC_GuidedStream_Clear(s);
  }
  return h;
fail:
  VC_GuidedStream_Clear(s); MotionFields_Stop(h); return MOTION_FIELD_INVALID;
}
MotionFieldHandle VFX_ComposeGuidedParticleEx(const VFX_GuidedParticleConfig *c) {
  if(!c) return MOTION_FIELD_INVALID;
  VFX_GuidedMotionConfig legacy=*c; legacy.output=VFX_GUIDED_PARTICLES;
  return VFX_ComposeGuidedMotionEx(&legacy);
}
void VFX_ComposeGuidedMotion(Vector3 source,Vector3 target) {
  VFX_GuidedMotionConfig c=VFX_GuidedMotion_DefaultConfig();
  c.source=source; c.target=target; VFX_ComposeGuidedMotionEx(&c);
}
void VFX_ComposeGuidedParticle(Vector3 source, Vector3 target) {
  VFX_GuidedParticleConfig c=VFX_GuidedParticle_DefaultConfig();
  c.source=source; c.target=target; VFX_ComposeGuidedParticleEx(&c);
}
#endif
