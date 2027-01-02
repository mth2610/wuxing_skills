#ifndef MAP_TOOLKIT_SHADOW_WORLD_H
#define MAP_TOOLKIT_SHADOW_WORLD_H

#include "maps/toolkit/map_shadow.h"

// For shaders that multiply light VP by an absolute world-space position.
void MapShadow_UpdateWorldShader(Shader shader);

#endif
