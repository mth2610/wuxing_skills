#ifndef CORE_CLUSTERED_LIGHTS_H
#define CORE_CLUSTERED_LIGHTS_H

#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

// AAA Phase 3 — Clustered Forward+ GPU Light Culling (16x9x24 Frustum Grid, up to 256 Lights).
// Unified scene light pool combining static map lights (lanterns, torches, braziers, runes)
// AND live dynamic VFXLight spell lights (mirrored automatically each frame).
// Binds to graphics SSBO slots 4 (lights), 5 (cluster grid), 6 (light index list) so slots
// 0..3 remain completely free for GPU particles, trails, meadow, and granular simulations.

#define CLUSTERED_MAX_LIGHTS          256
#define CLUSTERED_GRID_X              16
#define CLUSTERED_GRID_Y              9
#define CLUSTERED_GRID_Z              24
#define CLUSTERED_TOTAL_CLUSTERS      (CLUSTERED_GRID_X * CLUSTERED_GRID_Y * CLUSTERED_GRID_Z)
#define CLUSTERED_MAX_LIGHTS_PER_CELL 32

typedef enum {
    SCENE_LIGHT_POINT   = 0,
    SCENE_LIGHT_SPOT    = 1,
    SCENE_LIGHT_CAPSULE = 2
} SceneLightType;

typedef struct {
    Vector3 position;
    float   radius;
    Color   color;
    float   intensity;
    SceneLightType type;
    Vector3 direction;       // Unit direction for SPOT; end-point for CAPSULE
    float   innerConeDeg;    // Spot inner half-angle (degrees)
    float   outerConeDeg;    // Spot outer half-angle (degrees)
    float   sourceRadius;    // Representative-point specular radius (metres)
    float   volumetricGain;  // Froxel volumetric fog scattering multiplier
    int     shadowSlot;      // -1 = unshadowed; 0..7 = LocalShadowAtlas tile
} SceneLightDesc;

void ClusteredLights_Init(void);
void ClusteredLights_Shutdown(void);

// Static map light registry (cleared on map unload)
int  ClusteredLights_AddStatic(const SceneLightDesc *desc);
void ClusteredLights_ClearStatic(void);
int  ClusteredLights_GetStaticCount(void);

// Per-frame transient dynamic light (in addition to automatic VFXLight mirroring)
void ClusteredLights_PushDynamic(const SceneLightDesc *desc);

// Upload active lights to GPU SSBO and run 16x9x24 frustum cluster culling compute pass.
// Call once per frame BEFORE Forward+ opaque & Froxel fog passes.
void ClusteredLights_UpdateAndCull(Camera3D camera, int sceneWidth, int sceneHeight, float nearPlane, float farPlane);

// Bind graphics SSBOs (slots 4, 5, 6) for Forward+ shaders. Call once before 3D draws.
void ClusteredLights_BindGraphicsSSBOs(void);

// Push uniform metadata (u_clusteredEnabled, u_clusterGridParams, u_clusterDepthParams) to a shader.
void ClusteredLights_BindUniforms(Shader shader);

bool         ClusteredLights_IsActive(void);
int          ClusteredLights_GetActiveLightCount(void);
unsigned int ClusteredLights_GetLightSSBO(void);
unsigned int ClusteredLights_GetGridSSBO(void);
unsigned int ClusteredLights_GetIndexSSBO(void);

#endif // CORE_CLUSTERED_LIGHTS_H
