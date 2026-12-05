#ifndef CHARACTER_GARMENT_FIT_H
#define CHARACTER_GARMENT_FIT_H

#include "character/modular_character.h"

// Fits to the selected body in the shared humanoid bind pose and uploads the result.
Model GarmentFit_Create(Model body, Model source, Model innerLayer, ModularSlot slot, int *adjustedVertices);
void GarmentFit_Unload(Model *fitted, const Mesh *sourceMeshes);

// Adds conservative offsets for skin fully behind the fitted garment in bind space.
// Each entry of clearance is a zero-initialized array with one distance per body vertex.
bool GarmentFit_AccumulateClearance(Model body, Model garment, float *const clearance[]);
bool GarmentFit_AccumulateRobeClearance(Model body, Model garment, float *const clearance[]);

// Creates a copy of the trousers with covered fabric tucked toward the body.
// A zero model means the original trousers can be drawn as-is.
Model GarmentFit_CreateTuckedTrousers(Model body, Model trousers, Model robe, int *adjustedVertices);

#endif
