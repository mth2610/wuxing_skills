#include "environment/volumetric/volumetric.h"
#include "environment/volumetric/volumetric_gas_internal.h"

void Volumetric_Init(int width, int height) {
    VolumetricGas_Init(width, height);
    VolumetricFog_Init(width, height);
}

void Volumetric_Unload(void) {
    VolumetricGas_Unload();
    VolumetricFog_Unload();
}
