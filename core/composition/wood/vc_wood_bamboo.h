#ifndef VC_WOOD_BAMBOO_H
#define VC_WOOD_BAMBOO_H

#include "core/path_spline.h"

/* The inner cubic controls together carry 3/4 of the midpoint weight.
 * Keep the ends fixed as the caller loads and releases the bow. */
static void WoodVine_BambooPath(Vector3 start, Vector3 end, Vector3 bend,
                                Vector3 *points, int count)
{
    if (!points || count < 2) return;
    Vector3 a = {(2*start.x + end.x + 4*bend.x) / 3,
                 (2*start.y + end.y + 4*bend.y) / 3,
                 (2*start.z + end.z + 4*bend.z) / 3};
    Vector3 b = {(start.x + 2*end.x + 4*bend.x) / 3,
                 (start.y + 2*end.y + 4*bend.y) / 3,
                 (start.z + 2*end.z + 4*bend.z) / 3};
    for (int i = 0; i < count; ++i)
        points[i] = GetBezierPoint(start, a, b, end, (float)i / (float)(count - 1));
}

#endif
