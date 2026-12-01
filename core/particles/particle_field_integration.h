#ifndef CORE_PARTICLES_FIELD_INTEGRATION_H
#define CORE_PARTICLES_FIELD_INTEGRATION_H
#include "core/motion/motion_body.h"
/* Independent typed media require the material receiver integration even when
 * no explicit drag law is authored. An empty sample retains the legacy path. */
static inline bool ParticleField_UsesSharedIntegration(const FieldSample *sample)
{
    return sample && (sample->hasDragForce || sample->controllerCount > 0 ||
        (sample->mediumIsAbsolute && sample->mediumWeight > 0));
}
/* A body-authored aerodynamic cross section opts into the material solver,
 * even with no field. Legacy artistic relaxation stays unchanged otherwise. */
static inline bool ParticleField_UsesSharedIntegrationForBody(const FieldSample *sample,
                                                               const MotionBodyProfile *body)
{
    return ParticleField_UsesSharedIntegration(sample) ||
        (body && body->aerodynamicAreaM2 > 0.0f && body->aerodynamicDragCoefficient > 0.0f);
}
#endif
