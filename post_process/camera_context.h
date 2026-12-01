#ifndef POST_PROCESS_CAMERA_CONTEXT_H
#define POST_PROCESS_CAMERA_CONTEXT_H

#include "raylib.h"

// Biến camera toàn cục được định nghĩa trong main.c
extern Camera3D camera;

/* Snapshot metadata for the exact camera that wrote depth. The inverse
 * matrix must use GL NDC [-1,1] (before backend clip-space remapping).
 * Publish via SceneTargets_SetDepthCamera inside SceneTargets_Begin/End. */
typedef struct SceneDepthCamera {
    Camera3D camera;
    Matrix inverseViewProjection;
    float nearPlane, farPlane;
    Matrix viewProjection;
    bool hasViewProjection;
} SceneDepthCamera;

#endif // POST_PROCESS_CAMERA_CONTEXT_H
