#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "core/path_spline.c"
#include "core/composition/wood/vc_wood_bamboo.h"

int main(void)
{
    Vector3 path[21];
    Vector3 start = {1.0f, 1.3f, -1.0f}, end = {4.0f, 1.3f, -1.0f};
    Vector3 bend = {0.0f, -0.6f, 0.8f};
    WoodVine_BambooPath(start, end, bend, path, 21);
    assert(DistSq(path[0], start) < 1e-10 && DistSq(path[20], end) < 1e-10);
    assert(DistSq(path[10], (Vector3){2.5f, 0.7f, -0.2f}) < 1e-10);
    for (int i = 1; i <= 20; i++) assert(path[i].x > path[i - 1].x);
    WoodVine_BambooPath(start, end, (Vector3){0}, path, 21);
    for (int i = 0; i <= 20; i++)
        assert(DistSq(path[i], LerpSafe(start, end, i / 20.0)) < 1e-10);
    puts("PASS: bamboo holds endpoints through loading and straightening");
    return 0;
}
