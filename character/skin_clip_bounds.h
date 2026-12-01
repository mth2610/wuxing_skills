#ifndef WUXING_CHARACTER_SKIN_CLIP_BOUNDS_H
#define WUXING_CHARACTER_SKIN_CLIP_BOUNDS_H

#include "raylib.h"
#include <float.h>
#include <math.h>

// Enclose an affine bone transform of every bind point. The initial output
// also encloses bind points used by vertices without valid bone weights.
static inline bool Character_IncludeBoneBound(BoundingBox *out, BoundingBox bind, Matrix bone)
{
    const float lower[3] = {bind.min.x, bind.min.y, bind.min.z};
    const float upper[3] = {bind.max.x, bind.max.y, bind.max.z};
    const float rows[3][4] = {
        {bone.m0, bone.m4, bone.m8, bone.m12},
        {bone.m1, bone.m5, bone.m9, bone.m13},
        {bone.m2, bone.m6, bone.m10, bone.m14}
    };
    float min[3] = {out->min.x, out->min.y, out->min.z};
    float max[3] = {out->max.x, out->max.y, out->max.z};

    for (int axis = 0; axis < 3; axis++)
    {
        float lowerSupport = rows[axis][3];
        float upperSupport = lowerSupport;
        float magnitude = fabsf(lowerSupport);
        for (int i = 0; i < 3; i++)
        {
            float a = rows[axis][i] * lower[i];
            float b = rows[axis][i] * upper[i];
            if (!isfinite(a) || !isfinite(b)) return false;
            lowerSupport += fminf(a, b);
            upperSupport += fmaxf(a, b);
            magnitude += fmaxf(fabsf(a), fabsf(b));
        }
        if (!isfinite(lowerSupport) || !isfinite(upperSupport) || !isfinite(magnitude))
            return false;
        // Include float roundoff and the skinning weight-sum tolerance.
        float padding = 32.0f * FLT_EPSILON * (1.0f + magnitude);
        min[axis] = fminf(min[axis], lowerSupport - padding);
        max[axis] = fmaxf(max[axis], upperSupport + padding);
    }
    out->min = (Vector3){min[0], min[1], min[2]};
    out->max = (Vector3){max[0], max[1], max[2]};
    return true;
}

// Evaluate every corner against the homogeneous clip planes. The lower
// OpenGL depth plane (-w) remains conservative for Vulkan's [0, w] depth.
static inline bool Character_ClipOutside(BoundingBox bound, Matrix mvp)
{
    unsigned int outside = 0x3fu;
    for (unsigned int corner = 0; corner < 8 && outside; corner++)
    {
        double x = (corner & 1u) ? bound.max.x : bound.min.x;
        double y = (corner & 2u) ? bound.max.y : bound.min.y;
        double z = (corner & 4u) ? bound.max.z : bound.min.z;
        const float rows[4][4] = {
            {mvp.m0, mvp.m4, mvp.m8, mvp.m12},
            {mvp.m1, mvp.m5, mvp.m9, mvp.m13},
            {mvp.m2, mvp.m6, mvp.m10, mvp.m14},
            {mvp.m3, mvp.m7, mvp.m11, mvp.m15}
        };
        double clip[4], error[4];
        for (int axis = 0; axis < 4; axis++)
        {
            double a = rows[axis][0] * x, b = rows[axis][1] * y, c = rows[axis][2] * z;
            double d = rows[axis][3];
            clip[axis] = a + b + c + d;
            error[axis] = 32.0 * FLT_EPSILON * (1.0 + fabs(a) + fabs(b) + fabs(c) + fabs(d));
            if (!isfinite(clip[axis]) || !isfinite(error[axis])) return false;
        }
        unsigned int cornerOutside = 0;
        for (unsigned int axis = 0; axis < 3; axis++)
        {
            double margin = error[axis] + error[3];
            if (clip[axis] + clip[3] < -margin) cornerOutside |= 1u << (axis * 2u);
            if (clip[3] - clip[axis] < -margin) cornerOutside |= 2u << (axis * 2u);
        }
        outside &= cornerOutside;
    }
    return outside != 0;
}

#endif
