// Compatibility adapter for the legacy particle compute entry point.
#include "core/motion/shaders/motion_fields.glsl"

float fieldNoiseScalar(vec3 p) {
    return motionPhysicalNoise ? motionPerlin(p) : noiseScalar(p);
}

vec3 fieldCurlNoise(vec3 p) {
    return motionPhysicalNoise ? mLegacyCurl(p) : curlNoise3(p);
}

void motionIntegrate(uint idx, inout GpuParticleData particle) {
    float frameDt = min(u_dt, 1.0 / 15.0);
    if (!(frameDt > 0.0) || isnan(frameDt) || isinf(frameDt) || idx >= uint(motionBodies.length())) return;

    MotionGpuBody body = motionBodies[idx];
    vec3 pos = particle.pos_radius.xyz;
    vec3 vel = particle.vel_drag.xyz;
    int ffIdx = particleSlot(particle.ff_data.x, uFields.length());
    int substeps = (frameDt > (1.0 / 30.0)) ? 2 : 1;
    float subDt = frameDt / float(substeps);
    for (int s = 0; s < substeps; s++) {
        float offset = -float(substeps - s) * subDt;
        float sampleTime = u_time + offset;
        float viscosity = 0.0;
        vec3 externalAcceleration = vec3(0.0);
        if (ffIdx >= 0 && ffIdx < int(uFields.length())) {
            externalAcceleration = evalForceField(ffIdx, pos, vel, sampleTime, viscosity);
        }
        motionAdvanceStep(pos, vel, body, evalMotionBackgroundWind(pos, sampleTime),
                          externalAcceleration, viscosity, sampleTime, subDt, offset);
    }

    particle.pos_radius.xyz = pos;
    particle.vel_drag.xyz = vel;
    motionBodies[idx] = body;
}
