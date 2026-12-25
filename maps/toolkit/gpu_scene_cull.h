#ifndef MAPS_TOOLKIT_GPU_SCENE_CULL_H
#define MAPS_TOOLKIT_GPU_SCENE_CULL_H

#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

// AAA Phase 7 — GPU Frustum + Previous-Frame Hi-Z Occlusion Culling for Instanced Props.
// Tests bounding spheres against the 6 frustum planes and previous-frame Hi-Z depth pyramid,
// compacting visible instance indices into an output SSBO + indirect draw count buffer.

#define GPU_CULL_MAX_INSTANCES 8192

typedef struct {
    Vector4 sphere; // xyz = world center, w = bounding radius (m)
    Vector4 extra;  // x = lodMaxDist, y = instanceIndex, z/w = user metadata
} GpuCullInstance;

void         GpuSceneCull_Init(void);
void         GpuSceneCull_Shutdown(void);
bool         GpuSceneCull_IsReady(void);

// Upload & cull `count` instances against camera frustum + prev-frame Hi-Z pyramid.
void         GpuSceneCull_Dispatch(const GpuCullInstance *instances, int count,
                                   Camera3D camera, int screenW, int screenH);

unsigned int GpuSceneCull_GetVisibleIndexSSBO(void);
unsigned int GpuSceneCull_GetCounterSSBO(void);

#endif // MAPS_TOOLKIT_GPU_SCENE_CULL_H
