#ifndef VC_WOOD_VINE_CUT_H
#define VC_WOOD_VINE_CUT_H

/* Clip a fully grown tube at a fractional arc. The final ring retains its
 * radius, so a cut has an actual cross section instead of a tapered point. */
static int WoodVine_ClipTube(PMRmfTubeMesh *mesh, float arc)
{
    if (!mesh || mesh->segments < 1) return -1;
    if (arc < 0.0f) arc = 0.0f;
    if (arc > 1.0f) arc = 1.0f;
    float scaled = arc * mesh->segments;
    int lower = (int)scaled;
    if (lower >= mesh->segments) return mesh->segments;
    float t = scaled - lower;
    int end = lower + 1;
    for (int j = 0; j < mesh->radialSegs; ++j) {
        Vector3 a = mesh->rings[lower][j], b = mesh->rings[end][j];
        Vector3 n = mesh->normals[lower][j], m = mesh->normals[end][j];
        mesh->rings[end][j] = (Vector3){a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t};
        mesh->normals[end][j] = (Vector3){n.x + (m.x-n.x)*t, n.y + (m.y-n.y)*t, n.z + (m.z-n.z)*t};
    }
    Vector3 a = mesh->centers[lower], b = mesh->centers[end];
    mesh->centers[end] = (Vector3){a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t};
    mesh->arcs[end] = arc;
    mesh->segments = end;
    return end;
}
#endif
