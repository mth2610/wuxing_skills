#ifndef CORE_MOTION_PROFILE_H
#define CORE_MOTION_PROFILE_H

/* Component-neutral physical-motion data. A NULL profile leaves motion
 * integration to the caller; profiles are caller-owned immutable data and require no
 * allocation. Units are metres, seconds, kilograms, Newtons and N*s. */
#include "raylib.h"
#include <stdbool.h>
#include <math.h>
#include <stddef.h>
#include <float.h>

typedef struct ParticleDynamicsProfile {
    /* Positive kg^-1. It affects only force-in-Newtons and impulse inputs;
     * ForceField and WindZone remain acceleration fields independent of mass. */
    float inverseMassKg;
    float gravityScale;
    /* Simplified isotropic linear drag rate k in s^-1: v *= exp(-k * dt). */
    float linearDragPerSecond;
    float terminalSpeedMps;       /* <= 0 means no terminal-speed clamp. */
    float windAccelerationScale;  /* Multiplies WindZone acceleration. */
    float windCouplingHz;         /* Exponential relaxation rate to airflow. */
    float windSusceptibility;
    float steeringFrequencyHz;    /* Critically damped spline PD frequency. */
    float maxSteeringAccelMps2;   /* <= 0 disables the profile steering clamp. */
    /* Optional quadratic aerodynamic response relative to air; replaces
     * windCouplingHz when area/coefficient are positive. Units m^2, unitless,
     * kg/m^3. Zero area retains exponential artistic airflow relaxation. */
    float aerodynamicAreaM2;
    float aerodynamicDragCoefficient;
    float airDensityKgM3;
    /* Positive body density enables air buoyancy: displaced volume=m/rho.
     * Zero preserves legacy gravity without buoyancy. kg/m^3. */
    float densityKgM3;
} MotionBodyProfile;
/* Keep the historical typedef and struct tag source-compatible. No particle
 * storage, emission or rendering contract belongs in this header. */
typedef MotionBodyProfile ParticleDynamicsProfile;

static inline bool MotionProfile_FiniteVector(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}
static inline Vector3 MotionProfile_SafeResult(Vector3 v, Vector3 fallback) {
    return MotionProfile_FiniteVector(v)?v:
        (MotionProfile_FiniteVector(fallback)?fallback:(Vector3){0});
}
/* Gravity and Archimedes buoyancy use the same ambient gravity. Density=0
 * retains the old gravity-only profile; air defaults to 1.225 kg/m^3. */
static inline float MotionProfile_GravityAcceleration(const MotionBodyProfile *body)
{
    if (!body || !isfinite(body->gravityScale) || !isfinite(body->airDensityKgM3) ||
        !isfinite(body->densityKgM3)) return 0.0f;
    float rhoAir = body->airDensityKgM3 > 0 ? body->airDensityKgM3 : 1.225f;
    float buoyancyRatio = body->densityKgM3 > 0 ? rhoAir / body->densityKgM3 : 0;
    float a=9.81f * body->gravityScale * (buoyancyRatio - 1);
    return isfinite(a)?a:0.0f;
}

static inline bool MotionProfile_IsEnabled(const MotionBodyProfile *profile)
{
    return profile != NULL;
}

static inline Vector3 MotionProfile_ApplyImpulse(Vector3 velocity,
                                                      Vector3 impulseNs,
                                                      float inverseMassKg)
{
    if (!(inverseMassKg>0) || !isfinite(inverseMassKg))
        return MotionProfile_SafeResult(velocity,(Vector3){0});
    return MotionProfile_SafeResult((Vector3){velocity.x + impulseNs.x * inverseMassKg,
                     velocity.y + impulseNs.y * inverseMassKg,
                     velocity.z + impulseNs.z * inverseMassKg},velocity);
}

/* Acceleration fields use m/s^2 directly. Only the force input is converted
 * from Newtons through inverse mass, so mass never changes ForceField/WindZone
 * response. */
static inline Vector3 MotionProfile_ApplyAccelerationAndForce(
    Vector3 velocity, Vector3 accelerationMps2, Vector3 forceNewtons,
    float inverseMassKg, float dt)
{
    if (!(dt>0) || !isfinite(dt)) return MotionProfile_SafeResult(velocity,(Vector3){0});
    Vector3 total = MotionProfile_FiniteVector(accelerationMps2)?accelerationMps2:(Vector3){0};
    if (inverseMassKg > 0.0f && isfinite(inverseMassKg) && MotionProfile_FiniteVector(forceNewtons)) {
        total.x += forceNewtons.x * inverseMassKg;
        total.y += forceNewtons.y * inverseMassKg;
        total.z += forceNewtons.z * inverseMassKg;
    }
    return MotionProfile_SafeResult((Vector3){velocity.x + total.x * dt, velocity.y + total.y * dt,
                     velocity.z + total.z * dt},velocity);
}

static inline Vector3 MotionProfile_ApplyLinearDrag(Vector3 velocity,
                                                         float dragPerSecond,
                                                         float dt)
{
    float factor = (dragPerSecond > 0.0f && dt > 0.0f && isfinite(dt) && isfinite(dragPerSecond))
                       ? expf(-dragPerSecond * dt) : 1.0f;
    return MotionProfile_SafeResult((Vector3){velocity.x * factor, velocity.y * factor, velocity.z * factor},(Vector3){0});
}

static inline Vector3 MotionProfile_ClampTerminalSpeed(Vector3 velocity,
                                                            float terminalSpeedMps)
{
    if (!MotionProfile_FiniteVector(velocity)) return (Vector3){0};
    if (!(terminalSpeedMps>0) || !isfinite(terminalSpeedMps)) return velocity;
    float sq=velocity.x*velocity.x+velocity.y*velocity.y+velocity.z*velocity.z;
    if (isfinite(sq)) {
        if (sq<=terminalSpeedMps*terminalSpeedMps) return velocity;
        float scale=terminalSpeedMps/sqrtf(sq);
        return (Vector3){velocity.x*scale,velocity.y*scale,velocity.z*scale};
    }
    /* Rare large-value fallback, avoids overflow in squared norm. */
    double speed=sqrt((double)velocity.x*velocity.x+(double)velocity.y*velocity.y+(double)velocity.z*velocity.z);
    if (speed<=terminalSpeedMps) return velocity;
    double scale=terminalSpeedMps/speed;
    return (Vector3){(float)(velocity.x*scale),(float)(velocity.y*scale),(float)(velocity.z*scale)};
}

static inline Vector3 MotionProfile_CoupleToAirflow(Vector3 velocity,
                                                         Vector3 airflowVelocity,
                                                         float couplingHz, float dt)
{
    if (!MotionProfile_FiniteVector(velocity)) velocity=(Vector3){0};
    if (!(couplingHz>0) || !(dt>0) || !isfinite(dt) || !isfinite(couplingHz) ||
        !MotionProfile_FiniteVector(airflowVelocity)) return velocity;
    float k=couplingHz*dt;
    float alpha=k<0.01f?-expm1f(-k):1.0f-expf(-k);
    if (alpha>=1.0f) return airflowVelocity;
    Vector3 result={velocity.x+(airflowVelocity.x-velocity.x)*alpha,
                    velocity.y+(airflowVelocity.y-velocity.y)*alpha,
                    velocity.z+(airflowVelocity.z-velocity.z)*alpha};
    if (!MotionProfile_FiniteVector(result)) {
        float b=1.0f-alpha;
        result=(Vector3){velocity.x*b+airflowVelocity.x*alpha,velocity.y*b+airflowVelocity.y*alpha,
                         velocity.z*b+airflowVelocity.z*alpha};
    }
    return MotionProfile_SafeResult(result,velocity);
}

/* Legacy inline names remain visible to old transitive Motion includes. */
/* Gravity and Archimedes buoyancy use the same ambient gravity. Density=0
 * retains the old gravity-only profile; air defaults to 1.225 kg/m^3. */
static inline float ParticleDynamics_GravityAcceleration(const ParticleDynamicsProfile *body)
{
    return MotionProfile_GravityAcceleration(body);
}

static inline bool ParticleDynamics_IsEnabled(const ParticleDynamicsProfile *profile)
{
    return MotionProfile_IsEnabled(profile);
}

static inline Vector3 ParticleDynamics_ApplyImpulse(Vector3 velocity,
                                                      Vector3 impulseNs,
                                                      float inverseMassKg)
{
    return MotionProfile_ApplyImpulse(velocity, impulseNs, inverseMassKg);
}

/* Acceleration fields use m/s^2 directly. Only the force input is converted
 * from Newtons through inverse mass, so mass never changes ForceField/WindZone
 * response. */
static inline Vector3 ParticleDynamics_ApplyAccelerationAndForce(
    Vector3 velocity, Vector3 accelerationMps2, Vector3 forceNewtons,
    float inverseMassKg, float dt)
{
    return MotionProfile_ApplyAccelerationAndForce(velocity, accelerationMps2, forceNewtons, inverseMassKg, dt);
}

static inline Vector3 ParticleDynamics_ApplyLinearDrag(Vector3 velocity,
                                                         float dragPerSecond,
                                                         float dt)
{
    return MotionProfile_ApplyLinearDrag(velocity, dragPerSecond, dt);
}

static inline Vector3 ParticleDynamics_ClampTerminalSpeed(Vector3 velocity,
                                                            float terminalSpeedMps)
{
    return MotionProfile_ClampTerminalSpeed(velocity, terminalSpeedMps);
}

static inline Vector3 ParticleDynamics_CoupleToAirflow(Vector3 velocity,
                                                         Vector3 airflowVelocity,
                                                         float couplingHz, float dt)
{
    return MotionProfile_CoupleToAirflow(velocity, airflowVelocity, couplingHz, dt);
}

#endif
