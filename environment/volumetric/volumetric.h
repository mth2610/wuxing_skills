#ifndef WUXING_VOLUMETRIC_H
#define WUXING_VOLUMETRIC_H

#include "environment/volumetric/volumetric_fog.h"

/* Owns both atmospheric fog and simulated volumetric VFX. */
void Volumetric_Init(int width, int height);
void Volumetric_Unload(void);
void Volumetric_Update(float dt);

/* Prepare after the scene depth is available, then composite in the VFX
 * body pass before the atmospheric fog composite. */
bool Volumetric_HasPendingVFX(void);
void Volumetric_PrepareVFX(Camera3D camera);
void Volumetric_CompositeVFX(void);

#endif
