#ifndef CORE_MOTION_OBSTACLES_H
#define CORE_MOTION_OBSTACLES_H
#include "raylib.h"
#include <math.h>
#include <stdbool.h>

/* Static world-space, axis-aligned ellipsoid proxies. Not mesh colliders. */
#define MOTION_MAX_FIELD_OBSTACLES 24
/* Bound inputs so normalized distances and their squares stay representable
 * at ordinary game-world scales; reject degenerate proxy axes. */
typedef struct MotionObstacle {
    Vector3 center;
    Vector3 radii;
} MotionObstacle;
typedef struct MotionObstacleResponse {
    float shadowStrength;       /* 0..1: pressure-wave line-of-sight attenuation */
    float deflectionStrength;   /* 0..1: inward normal component removed */
    float skinFraction;         /* 0.01..1: soft shell in normalized ellipsoid units */
} MotionObstacleResponse;
typedef int (*MotionObstacleQueryFn)(Vector3 center, float radiusM,
                                    MotionObstacle *out, int capacity);
static inline bool MotionObstacle_Finite3(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}
static inline bool MotionObstacle_IsValid(const MotionObstacle *o) {
    return o && MotionObstacle_Finite3(o->center) && MotionObstacle_Finite3(o->radii) &&
        o->radii.x>=.001f && o->radii.y>=.001f && o->radii.z>=.001f &&
        o->radii.x<=1e10f && o->radii.y<=1e10f && o->radii.z<=1e10f &&
        fabsf(o->center.x)<=1e10f && fabsf(o->center.y)<=1e10f && fabsf(o->center.z)<=1e10f;
}
#endif
