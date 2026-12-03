#ifndef WUXING_VOLUMETRIC_RENDER_INTERNAL_H
#define WUXING_VOLUMETRIC_RENDER_INTERNAL_H

#include "raylib.h"
#include "raymath.h"

/* Match the unjittered scene projection used by MyBeginMode3D. */
static inline Matrix Volumetric_MakeProjection(Camera3D camera, float aspect) {
    if (camera.projection == CAMERA_ORTHOGRAPHIC) {
        double top = camera.fovy * 0.5;
        double right = top * aspect;
        return MatrixOrtho(-right, right, -top, top, 0.0001, 150.0);
    }

    double top = tan(camera.fovy * 0.5 * DEG2RAD);
    double right = top * aspect;
    return MatrixFrustum(-right, right, -top, top, 1.0, 1000.0);
}

#endif
