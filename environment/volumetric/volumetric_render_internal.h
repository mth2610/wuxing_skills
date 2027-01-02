#ifndef WUXING_VOLUMETRIC_RENDER_INTERNAL_H
#define WUXING_VOLUMETRIC_RENDER_INTERNAL_H

#include "post_process/scene_targets.h"
#include "raylib.h"
#include "raymath.h"
#include <math.h>

/* Match the unjittered scene projection used by MyBeginMode3D. */
static inline Matrix Volumetric_MakeProjection(Camera3D camera, float aspect) {
    if (camera.projection == CAMERA_ORTHOGRAPHIC) {
        double top = camera.fovy * 0.5;
        double right = top * aspect;
        return MatrixOrtho(-right, right, -top, top, 0.0001, 150.0);
    }

    double nearP = (double)SceneTargets_GetNearPlane();
    double farP  = (double)SceneTargets_GetFarPlane();
    if (!isfinite(nearP) || nearP <= 0.0) nearP = 0.01;
    if (!isfinite(farP) || farP <= nearP) farP = nearP + 150.0;
    double top = nearP * tan(camera.fovy * 0.5 * DEG2RAD);
    double right = top * aspect;
    return MatrixFrustum(-right, right, -top, top, nearP, farP);
}

#endif
