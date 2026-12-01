// Compatibility adapter for the legacy particle compute entry point.
#include "core/motion/shaders/motion_fields.glsl"

float fieldNoiseScalar(vec3 p) {
    return motionPhysicalNoise ? motionPerlin(p) : noiseScalar(p);
}

vec3 fieldCurlNoise(vec3 p) {
    return motionPhysicalNoise ? mLegacyCurl(p) : curlNoise3(p);
}

void motionIntegrate(uint idx, inout GpuParticleData particle) {
    float dt = min(u_dt, 1.0 / 30.0);
    if (!(dt > 0.0) || isnan(dt) || isinf(dt) || idx >= uint(motionBodies.length())) return;

    MotionGpuBody body = motionBodies[idx];
    vec3 pos = particle.pos_radius.xyz;
    vec3 vel = particle.vel_drag.xyz;
    float viscosity = 0.0;
    vec3 externalAcceleration = vec3(0.0);

    int ffIdx = particleSlot(particle.ff_data.x, uFields.length());
    if (ffIdx >= 0 && ffIdx < int(uFields.length())) {
        externalAcceleration = evalForceField(ffIdx, pos, vel, u_time, viscosity);
    }

    motionAdvanceStep(pos, vel, body, evalMotionBackgroundWind(pos, u_time),
                      externalAcceleration, viscosity, u_time, dt, 0.0);

    particle.pos_radius.xyz = pos;
    particle.vel_drag.xyz = vel;
    motionBodies[idx] = body;
}
