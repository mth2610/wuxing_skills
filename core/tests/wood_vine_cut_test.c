#include <math.h>
#include <stdio.h>
typedef struct { float x, y, z; } Vector3;
typedef struct { Vector3 rings[5][4], normals[5][4], centers[5]; float arcs[5]; int segments, radialSegs; } PMRmfTubeMesh;
#include "core/composition/wood/vc_wood_vine_cut.h"
int main(void) {
    PMRmfTubeMesh m = {0}; m.segments=4; m.radialSegs=4;
    for (int i=0;i<=4;i++) {
        m.centers[i]=(Vector3){0,(float)i,0}; m.arcs[i]=i/4.0f;
        for (int j=0;j<4;j++) { m.rings[i][j]=(Vector3){1,(float)i,(float)j}; m.normals[i][j]=(Vector3){1,0,0}; }
    }
    int end=WoodVine_ClipTube(&m,0.625f);
    if(end!=3 || m.segments!=3 || fabsf(m.centers[end].y-2.5f)>1e-6f ||
       fabsf(m.rings[end][0].x-1)>1e-6f || fabsf(m.arcs[end]-.625f)>1e-6f) {
        puts("FAIL: cut must preserve radius at the interpolated arc"); return 1;
    }
    PMRmfTubeMesh whole = {0}; whole.segments=4; whole.radialSegs=4;
    if (WoodVine_ClipTube(&whole, 1.0f) != 4 || whole.segments != 4 ||
        WoodVine_ClipTube(NULL, 0.5f) != -1) {
        puts("FAIL: endpoint and invalid input handling"); return 1;
    }
    puts("PASS: cut interpolates the final ring and preserves its cross section");
    return 0;
}
