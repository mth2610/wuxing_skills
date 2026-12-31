#include "character/garment_fit.h"
#include "raymath.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Vector3 min, max;
} FitBounds;

typedef struct {
    Vector3 a, ab, ac;
    FitBounds bounds;
    const Mesh *mesh;
    int vertices[3];
} FitTriangle;

typedef struct {
    FitBounds bounds;
    int first, count, next;
} FitNode;

typedef struct {
    FitTriangle *triangles;
    FitNode *nodes;
    int nodeCount;
} FitSurface;

static float Component(Vector3 p, int axis)
{
    return axis == 0 ? p.x : axis == 1 ? p.y : p.z;
}

static Vector3 MeshVector(const float *data, int vertex)
{
    return (Vector3){data[3*vertex], data[3*vertex + 1], data[3*vertex + 2]};
}

static bool FinitePoint(Vector3 p)
{
    return isfinite(p.x) && isfinite(p.y) && isfinite(p.z);
}

static void BuildNode(FitSurface *surface, int first, int count, int depth)
{
    int index = surface->nodeCount++;
    FitBounds bounds = surface->triangles[first].bounds;
    for (int i = first + 1; i < first + count; ++i)
    {
        FitBounds other = surface->triangles[i].bounds;
        bounds.min = Vector3Min(bounds.min, other.min);
        bounds.max = Vector3Max(bounds.max, other.max);
    }
    surface->nodes[index] = (FitNode){bounds, first, count, index + 1};
    if (count <= 8 || depth >= 24) return;

    Vector3 span = Vector3Subtract(bounds.max, bounds.min);
    int axis = (span.x >= span.y && span.x >= span.z) ? 0 : (span.y >= span.z ? 1 : 2);
    float split = Component(bounds.min, axis) + Component(bounds.max, axis);
    int mid = first;
    for (int i = first; i < first + count; ++i)
    {
        FitTriangle *tri = &surface->triangles[i];
        if (Component(tri->bounds.min, axis) + Component(tri->bounds.max, axis) >= split) continue;
        FitTriangle swap = *tri;
        *tri = surface->triangles[mid];
        surface->triangles[mid++] = swap;
    }
    if (mid == first || mid == first + count) return;

    BuildNode(surface, first, mid - first, depth + 1);
    BuildNode(surface, mid, first + count - mid, depth + 1);
    surface->nodes[index].next = surface->nodeCount;
    surface->nodes[index].count = 0;
}

static void FreeSurface(FitSurface *surface)
{
    free(surface->triangles);
    free(surface->nodes);
}

static bool BuildSurface(Model model, FitSurface *surface)
{
    if (!model.meshes || model.meshCount <= 0) return false;
    int capacity = 0;
    for (int m = 0; m < model.meshCount; ++m)
    {
        const Mesh *mesh = &model.meshes[m];
        if (!mesh->vertices || mesh->triangleCount <= 0 || mesh->vertexCount <= 0) continue;
        if (mesh->vertexCount > INT_MAX/4 || mesh->triangleCount > INT_MAX/3 - capacity) return false;
        capacity += mesh->triangleCount;
    }
    if (!capacity || (size_t)capacity > SIZE_MAX / sizeof(FitTriangle) ||
        (size_t)capacity > SIZE_MAX / (2*sizeof(FitNode))) return false;

    surface->triangles = malloc((size_t)capacity * sizeof(FitTriangle));
    surface->nodes = malloc((size_t)capacity * 2 * sizeof(FitNode));
    if (!surface->triangles || !surface->nodes)
    {
        FreeSurface(surface);
        return false;
    }

    int count = 0;
    for (int m = 0; m < model.meshCount; ++m)
    {
        const Mesh *mesh = &model.meshes[m];
        if (!mesh->vertices || mesh->vertexCount <= 0) continue;
        int triangleCount = mesh->triangleCount;
        if (!mesh->indices && triangleCount > mesh->vertexCount/3) triangleCount = mesh->vertexCount/3;
        for (int t = 0; t < triangleCount; ++t)
        {
            int a = mesh->indices ? mesh->indices[3*t] : 3*t;
            int b = mesh->indices ? mesh->indices[3*t + 1] : 3*t + 1;
            int c = mesh->indices ? mesh->indices[3*t + 2] : 3*t + 2;
            if (a >= mesh->vertexCount || b >= mesh->vertexCount || c >= mesh->vertexCount) continue;
            Vector3 va = MeshVector(mesh->vertices, a);
            Vector3 vb = MeshVector(mesh->vertices, b);
            Vector3 vc = MeshVector(mesh->vertices, c);
            if (!FinitePoint(va) || !FinitePoint(vb) || !FinitePoint(vc)) continue;
            FitBounds bounds = {Vector3Min(va, Vector3Min(vb, vc)), Vector3Max(va, Vector3Max(vb, vc))};
            surface->triangles[count++] = (FitTriangle){
                va, Vector3Subtract(vb, va), Vector3Subtract(vc, va), bounds, mesh, {a, b, c}
            };
        }
    }
    if (!count)
    {
        FreeSurface(surface);
        return false;
    }
    BuildNode(surface, 0, count, 0);
    return true;
}

typedef struct {
    Vector3 origin, direction, inverse;
} FitRay;

typedef struct {
    const FitTriangle *triangle;
    float u, v, gap;
} FitContact;

static bool EntersBounds(const FitRay *ray, FitBounds bounds, float limit)
{
    float enter = 0.0f, leave = limit;
    for (int axis = 0; axis < 3; ++axis)
    {
        float o = Component(ray->origin, axis);
        float lo = Component(bounds.min, axis), hi = Component(bounds.max, axis);
        float inv = Component(ray->inverse, axis);
        if (inv == 0.0f)
        {
            if (o < lo || o > hi) return false;
            continue;
        }
        float near = ((inv > 0.0f ? lo : hi) - o)*inv;
        float far = ((inv > 0.0f ? hi : lo) - o)*inv;
        if (near > enter) enter = near;
        if (far < leave) leave = far;
        if (enter > leave) return false;
    }
    return true;
}

static float TraceSurface(const FitSurface *surface, Vector3 origin, Vector3 direction, float limit, FitContact *contact, bool anyHit)
{
    const FitRay ray = {origin, direction, {
        fabsf(direction.x) > 1e-8f ? 1.0f/direction.x : 0.0f,
        fabsf(direction.y) > 1e-8f ? 1.0f/direction.y : 0.0f,
        fabsf(direction.z) > 1e-8f ? 1.0f/direction.z : 0.0f
    }};
    // Nodes are stored in preorder. Skip the entire subtree on a miss,
    // retaining left-first traversal and the same tie-breaking for contacts.
    for (int index = 0; index < surface->nodeCount;)
    {
        const FitNode *node = &surface->nodes[index];
        if (!EntersBounds(&ray, node->bounds, limit))
        {
            index = node->next;
            continue;
        }
        ++index;
        for (int i = node->first; i < node->first + node->count; ++i)
        {
            const FitTriangle *tri = &surface->triangles[i];
            Vector3 cross = Vector3CrossProduct(ray.direction, tri->ac);
            float det = Vector3DotProduct(tri->ab, cross);
            if (fabsf(det) < 1e-9f) continue;
            Vector3 rel = Vector3Subtract(ray.origin, tri->a);
            float u = Vector3DotProduct(rel, cross) / det;
            if (u < -1e-5f || u > 1.00001f) continue;
            Vector3 q = Vector3CrossProduct(rel, tri->ab);
            float v = Vector3DotProduct(ray.direction, q) / det;
            if (v < -1e-5f || u + v > 1.00001f) continue;
            float t = Vector3DotProduct(tri->ac, q) / det;
            if (t >= 0.0f && t < limit)
            {
                if (anyHit) return t;
                limit = t;
                if (contact) *contact = (FitContact){tri, u, v, 0.0f};
            }
        }
    }
    return limit;
}

static float Trace(const FitSurface *surface, Vector3 origin, Vector3 direction, float limit, FitContact *contact)
{
    return TraceSurface(surface, origin, direction, limit, contact, false);
}

static bool Occluded(const FitSurface *surface, Vector3 origin, Vector3 direction, float limit)
{
    return TraceSurface(surface, origin, direction, limit, NULL, true) < limit;
}

static const char *ShortBoneName(const char *name)
{
    const char *separator = strrchr(name, ':');
    return separator ? separator + 1 : name;
}

static Vector3 BonePosition(Model body, const char *name, Vector3 fallback)
{
    if (!body.skeleton.bones || !body.skeleton.bindPose) return fallback;
    for (int b = 0; b < body.skeleton.boneCount; ++b)
    {
        Vector3 p = body.skeleton.bindPose[b].translation;
        if (strcmp(ShortBoneName(body.skeleton.bones[b].name), name) == 0 && FinitePoint(p)) return p;
    }
    return fallback;
}

static float SmoothRamp(float start, float end, float value)
{
    float t = Clamp((value - start)/(end - start), 0.0f, 1.0f);
    return t*t*(3.0f - 2.0f*t);
}

static Vector3 OutwardCorrection(const FitSurface *body, const FitSurface *innerLayer, Vector3 p, Vector3 center,
                                  float searchRadius, float clearance, FitContact *contact)
{
    Vector3 radial = Vector3Subtract(p, center);
    float radius = Vector3Length(radial);
    if (radius < 0.009f || radius >= searchRadius + clearance) return (Vector3){0};
    Vector3 outward = Vector3Scale(radial, 1.0f/radius);
    Vector3 outside = Vector3Add(center, Vector3Scale(outward, searchRadius));
    float hit = Trace(body, outside, Vector3Negate(outward), searchRadius, contact);
    contact->gap = radius - (searchRadius - hit);
    if (innerLayer->nodeCount && p.y <= innerLayer->nodes[0].bounds.max.y)
        hit = Trace(innerLayer, outside, Vector3Negate(outward), hit, NULL);
    if (hit >= searchRadius) return (Vector3){0};
    float push = Clamp(searchRadius - hit + clearance - radius, 0.0f, 0.11f);
    return Vector3Scale(outward, push);
}

enum { FIT_MAX_BONES = UCHAR_MAX + 1 };

static void MapFitBones(Model body, Model garment, int map[FIT_MAX_BONES], bool cloth[FIT_MAX_BONES])
{
    for (int b = 0; b < FIT_MAX_BONES; ++b) map[b] = -1;
    if (!body.skeleton.bones || !garment.skeleton.bones ||
        body.skeleton.boneCount > FIT_MAX_BONES || garment.skeleton.boneCount > FIT_MAX_BONES) return;

    for (int g = 0; g < garment.skeleton.boneCount; ++g)
    {
        const char *name = ShortBoneName(garment.skeleton.bones[g].name);
        cloth[g] = strncmp(name, "cloth", 5) == 0;
        for (int b = 0; b < body.skeleton.boneCount; ++b)
        {
            if (strcmp(ShortBoneName(body.skeleton.bones[b].name), name) != 0) continue;
            map[b] = g;
            break;
        }
    }

    for (int b = 0; b < body.skeleton.boneCount; ++b)
    {
        if (map[b] >= 0) continue;
        int ancestor = body.skeleton.bones[b].parent;
        for (int step = 0; ancestor >= 0 && ancestor < body.skeleton.boneCount &&
             step < body.skeleton.boneCount; ++step)
        {
            if (map[ancestor] >= 0)
            {
                map[b] = map[ancestor];
                break;
            }
            ancestor = body.skeleton.bones[ancestor].parent;
        }
    }
}

// Only the joints present on the input vertices can contribute. Scan in
// ascending index order so equal weights keep their original tie-break.
static void SelectFitWeights(float influence[FIT_MAX_BONES], int last,
                             unsigned char joints[4], float weights[4])
{
    float total = 0.0f;
    for (int j = 0; j < 4; ++j)
    {
        int best = 0;
        for (int b = 1; b <= last; ++b)
            if (influence[b] > influence[best]) best = b;
        joints[j] = (unsigned char)best;
        weights[j] = influence[best];
        total += weights[j];
        influence[best] = 0.0f;
    }
    if (total > 0.0f)
        for (int j = 0; j < 4; ++j) weights[j] /= total;
}

static void TransferContactWeights(const FitContact *contact, const int map[FIT_MAX_BONES],
                                   const bool cloth[FIT_MAX_BONES], float strength,
                                   unsigned char joints[4], float weights[4])
{
    if (!contact->triangle || strength <= 0.0f || contact->gap > 0.09f) return;
    const FitTriangle *triangle = contact->triangle;
    const Mesh *skin = triangle->mesh;
    if (!skin->boneWeights || !skin->boneIndices) return;

    float clothWeight = 0.0f;
    for (int i = 0; i < 4; ++i)
        if (cloth[joints[i]]) clothWeight += weights[i];
    float blend = strength * (1.0f - SmoothRamp(0.035f, 0.09f, contact->gap)) *
        (1.0f - SmoothRamp(0.08f, 0.35f, clothWeight));
    if (blend <= 0.001f) return;

    const float barycentric[] = {1.0f - contact->u - contact->v, contact->u, contact->v};
    float influence[FIT_MAX_BONES] = {0};
    float total = 0.0f;
    int last = 0;
    for (int v = 0; v < 3; ++v)
    {
        int base = 4 * triangle->vertices[v];
        for (int j = 0; j < 4; ++j)
        {
            int bone = map[skin->boneIndices[base + j]];
            float weight = fmaxf(0.0f, barycentric[v] * skin->boneWeights[base + j]);
            if (bone < 0 || weight <= 0.0f) continue;
            if (bone > last) last = bone;
            influence[bone] += weight;
            total += weight;
        }
    }
    if (total < 0.75f) return;

    for (int b = 0; b <= last; ++b) influence[b] *= blend / total;
    for (int j = 0; j < 4; ++j)
    {
        if (joints[j] > last) last = joints[j];
        influence[joints[j]] += weights[j] * (1.0f - blend);
    }
    SelectFitWeights(influence, last, joints, weights);
}

static void FreeFitGeometry(Mesh *mesh, const Mesh *source)
{
#define FREE_GEOMETRY(field)                                      \
    if (mesh->field != source->field)                             \
    {                                                            \
        free(mesh->field);                                        \
        mesh->field = source->field;                              \
    }
    FREE_GEOMETRY(vertices);
    FREE_GEOMETRY(normals);
    FREE_GEOMETRY(texcoords);
    FREE_GEOMETRY(texcoords2);
    FREE_GEOMETRY(tangents);
    FREE_GEOMETRY(colors);
    FREE_GEOMETRY(indices);
    FREE_GEOMETRY(boneWeights);
    FREE_GEOMETRY(boneIndices);
#undef FREE_GEOMETRY
}

static void *CopyAttribute(const void *source, size_t count, size_t capacity, size_t entrySize)
{
    if (!source) return NULL;
    void *copy = malloc(capacity * entrySize);
    if (copy) memcpy(copy, source, count * entrySize);
    return copy;
}

static bool CopyFitGeometry(const Mesh *source, Mesh *mesh, int capacity, int triangleCapacity, bool refine)
{
    *mesh = *source;
#define COPY_GEOMETRY(field, width)                                                     \
    mesh->field = CopyAttribute(source->field, (size_t)source->vertexCount * (width),    \
                                 (size_t)capacity * (width), sizeof(*mesh->field));     \
    if (source->field && !mesh->field) goto fail
    COPY_GEOMETRY(vertices, 3);
    COPY_GEOMETRY(boneIndices, 4);
    COPY_GEOMETRY(boneWeights, 4);
    if (refine)
    {
        COPY_GEOMETRY(normals, 3);
        COPY_GEOMETRY(texcoords, 2);
        COPY_GEOMETRY(texcoords2, 2);
        COPY_GEOMETRY(tangents, 4);
        COPY_GEOMETRY(colors, 4);
        mesh->indices = malloc((size_t)triangleCapacity * 3 * sizeof(*mesh->indices));
        if (!mesh->indices) goto fail;
        mesh->triangleCount = 0;
    }
#undef COPY_GEOMETRY
    return true;

fail:
    FreeFitGeometry(mesh, source);
    return false;
}

typedef struct {
    uint32_t key;
    int vertex;
} FitEdge;

typedef struct {
    Mesh *mesh;
    FitEdge *edges;
    uint32_t edgeMask;
    int vertexCapacity, triangleCapacity;
} FitRefinement;

static int AddMidpoint(FitRefinement *refinement, int a, int b)
{
    Mesh *mesh = refinement->mesh;
    uint32_t key = ((uint32_t)(a < b ? a : b) << 16) | (uint32_t)(a < b ? b : a);
    uint32_t slot = (key ^ (key >> 16)) * UINT32_C(2654435761) & refinement->edgeMask;
    while (refinement->edges[slot].key && refinement->edges[slot].key != key)
        slot = (slot + 1) & refinement->edgeMask;
    if (refinement->edges[slot].key) return refinement->edges[slot].vertex;
    if (mesh->vertexCount == refinement->vertexCapacity) return -1;
    int v = mesh->vertexCount++;
    refinement->edges[slot] = (FitEdge){key, v};

#define INTERPOLATE(field, width)                                                               \
    if (mesh->field)                                                                            \
        for (int c = 0; c < (width); ++c)                                                        \
            mesh->field[(width)*v + c] = (mesh->field[(width)*a + c] + mesh->field[(width)*b + c]) * 0.5f
    INTERPOLATE(vertices, 3);
    INTERPOLATE(normals, 3);
    INTERPOLATE(texcoords, 2);
    INTERPOLATE(texcoords2, 2);
    INTERPOLATE(tangents, 4);
    INTERPOLATE(colors, 4);
#undef INTERPOLATE
    if (mesh->normals)
    {
        Vector3 n = Vector3Normalize(MeshVector(mesh->normals, v));
        mesh->normals[3*v] = n.x;
        mesh->normals[3*v + 1] = n.y;
        mesh->normals[3*v + 2] = n.z;
    }
    if (mesh->tangents) mesh->tangents[4*v + 3] = mesh->tangents[4*a + 3];
    if (mesh->boneWeights && mesh->boneIndices)
    {
        float influence[FIT_MAX_BONES] = {0};
        int last = 0;
        for (int j = 0; j < 4; ++j)
        {
            int jointA = mesh->boneIndices[4*a + j];
            int jointB = mesh->boneIndices[4*b + j];
            if (jointA > last) last = jointA;
            if (jointB > last) last = jointB;
            influence[jointA] += 0.5f*mesh->boneWeights[4*a + j];
            influence[jointB] += 0.5f*mesh->boneWeights[4*b + j];
        }
        SelectFitWeights(influence, last, &mesh->boneIndices[4*v], &mesh->boneWeights[4*v]);
    }
    return v;
}

static bool RefineTriangle(FitRefinement *refinement, int a, int b, int c, int depth)
{
    Mesh *mesh = refinement->mesh;
    Vector3 va = MeshVector(mesh->vertices, a);
    Vector3 vb = MeshVector(mesh->vertices, b);
    Vector3 vc = MeshVector(mesh->vertices, c);
    float ab = Vector3DistanceSqr(va, vb), bc = Vector3DistanceSqr(vb, vc), ca = Vector3DistanceSqr(vc, va);
    const float limit = 0.075f * 0.075f;
    if (fmaxf(ab, fmaxf(bc, ca)) > limit && depth < 15)
    {
        if (bc > ab && bc >= ca) { int first = a; a = b; b = c; c = first; }
        else if (ca > ab && ca > bc) { int last = c; c = b; b = a; a = last; }
        int midpoint = AddMidpoint(refinement, a, b);
        return midpoint >= 0 && RefineTriangle(refinement, a, midpoint, c, depth + 1) &&
            RefineTriangle(refinement, midpoint, b, c, depth + 1);
    }
    if (mesh->triangleCount == refinement->triangleCapacity) return false;
    int output = 3 * mesh->triangleCount++;
    mesh->indices[output] = (unsigned short)a;
    mesh->indices[output + 1] = (unsigned short)b;
    mesh->indices[output + 2] = (unsigned short)c;
    return true;
}

static bool RefineFitGeometry(const Mesh *source, Mesh *mesh)
{
    if (!source->indices || !source->vertices || source->vertexCount <= 0 || source->vertexCount > 24000 ||
        source->triangleCount <= 0 || source->triangleCount > 20000) return false;
    bool needsRefinement = false;
    for (int t = 0; t < source->triangleCount && !needsRefinement; ++t)
    {
        const unsigned short *tri = &source->indices[3*t];
        for (int e = 0; e < 3; ++e)
        {
            int a = tri[e], b = tri[(e + 1) % 3];
            if (a >= source->vertexCount || b >= source->vertexCount) return false;
            if (Vector3DistanceSqr(MeshVector(source->vertices, a), MeshVector(source->vertices, b)) > 0.075f*0.075f)
                needsRefinement = true;
        }
    }
    if (!needsRefinement) return false;
    int vertexCapacity = source->vertexCount + source->triangleCount * 12;
    if (vertexCapacity > USHRT_MAX) vertexCapacity = USHRT_MAX;
    int triangleCapacity = source->triangleCount * 24;
    if (triangleCapacity > 100000) triangleCapacity = 100000;
    uint32_t edgeCapacity = 1;
    while (edgeCapacity < 2u*(uint32_t)vertexCapacity) edgeCapacity *= 2;
    FitEdge *edges = calloc(edgeCapacity, sizeof(*edges));
    if (!edges) return false;
    bool valid = CopyFitGeometry(source, mesh, vertexCapacity, triangleCapacity, true);
    if (valid)
    {
        FitRefinement refinement = {mesh, edges, edgeCapacity - 1, vertexCapacity, triangleCapacity};
        for (int t = 0; t < source->triangleCount; ++t)
        {
            const unsigned short *triangle = &source->indices[3*t];
            if (triangle[0] >= source->vertexCount || triangle[1] >= source->vertexCount || triangle[2] >= source->vertexCount ||
                !RefineTriangle(&refinement, triangle[0], triangle[1], triangle[2], 0))
            {
                valid = false;
                break;
            }
        }
        if (!valid) FreeFitGeometry(mesh, source);
        else
        {
#define COMPACT_ATTRIBUTE(field, count)                                      \
    if (mesh->field)                                                        \
    {                                                                       \
        void *resized = realloc(mesh->field, (size_t)(count) * sizeof(*mesh->field)); \
        if (resized) mesh->field = resized;                                  \
    }
            COMPACT_ATTRIBUTE(vertices, 3 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(normals, 3 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(texcoords, 2 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(texcoords2, 2 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(tangents, 4 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(colors, 4 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(boneIndices, 4 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(boneWeights, 4 * mesh->vertexCount);
            COMPACT_ATTRIBUTE(indices, 3 * mesh->triangleCount);
#undef COMPACT_ATTRIBUTE
        }
    }
    free(edges);
    return valid;
}

static int Conform(Model body, Model source, Model innerLayer, ModularSlot slot, Model fitted)
{
    FitSurface surface = {0};
    if (!BuildSurface(body, &surface)) return -1;
    FitSurface garmentSurface = {0};
    FitSurface innerSurface = {0};
    bool hasInnerLayer = innerLayer.meshCount > 0 && BuildSurface(innerLayer, &innerSurface);
    bool fitShoulders = (slot == MODULAR_SLOT_TORSO || slot == MODULAR_SLOT_FULL_OUTFIT) &&
        BuildSurface(fitted, &garmentSurface);

    Vector3 hips = BonePosition(body, "Hips", (Vector3){0, 0.95f, 0});
    Vector3 arm[] = {
        BonePosition(body, "RightArm", (Vector3){-0.22f, 1.48f, 0}),
        BonePosition(body, "LeftArm", (Vector3){0.22f, 1.48f, 0})
    };
    Vector3 hand[] = {
        BonePosition(body, "RightHand", (Vector3){-0.72f, 1.48f, 0}),
        BonePosition(body, "LeftHand", (Vector3){0.72f, 1.48f, 0})
    };
    Vector3 knee[] = {
        BonePosition(body, "RightLeg", (Vector3){-0.10f, 0.48f, 0}),
        BonePosition(body, "LeftLeg", (Vector3){0.10f, 0.48f, 0})
    };
    Vector3 foot[] = {
        BonePosition(body, "RightFoot", (Vector3){-0.10f, 0.08f, 0}),
        BonePosition(body, "LeftFoot", (Vector3){0.10f, 0.08f, 0})
    };
    Vector3 thigh[] = {
        BonePosition(body, "RightUpLeg", (Vector3){-0.10f, 0.90f, 0}),
        BonePosition(body, "LeftUpLeg", (Vector3){0.10f, 0.90f, 0})
    };
    bool lower = slot == MODULAR_SLOT_LEGS || slot == MODULAR_SLOT_BOOTS;
    bool layeredSkirt = fitShoulders && hasInnerLayer && garmentSurface.nodes[0].bounds.min.y < hips.y - 0.30f;
    float clearance = lower || slot == MODULAR_SLOT_BRACERS ? 0.012f : 0.022f;
    int boneMap[FIT_MAX_BONES];
    bool clothBones[FIT_MAX_BONES] = {0};
    MapFitBones(body, source, boneMap, clothBones);
    int pushed = 0;
    for (int m = 0; m < fitted.meshCount; ++m)
    {
        Mesh *mesh = &fitted.meshes[m];
        if (!mesh->vertices) continue;
        for (int i = 0; i < mesh->vertexCount; ++i)
        {
            Vector3 p = MeshVector(mesh->vertices, i);
            Vector3 offset = {0};
            FitContact adjacent = {0}, central = {0}, shoulder = {0};
            float centralWeight = 1.0f;
            float shoulderWeight = 0.0f;
            if (FinitePoint(p))
            {
                int side = p.x >= hips.x;
                Vector3 trunk = {hips.x, p.y, hips.z + 0.018f};
                if (lower)
                {
                    Vector3 proximal = p.y >= knee[side].y ? thigh[side] : knee[side];
                    Vector3 distal = p.y >= knee[side].y ? knee[side] : foot[side];
                    float t = Clamp((proximal.y - p.y)/fmaxf(proximal.y - distal.y, 0.01f), 0.0f, 1.0f);
                    Vector3 axis = Vector3Lerp(proximal, distal, t);
                    axis.y = p.y;
                    float footWeight = 1.0f - SmoothRamp(foot[side].y, foot[side].y + 0.12f, p.y);
                    axis.z += 0.045f*footWeight;
                    float outer = Lerp(0.14f, 0.18f, footWeight);
                    float medial = SmoothRamp(0.0f, 0.07f, (axis.x - p.x)*(side ? 1.0f : -1.0f));
                    outer = Lerp(outer, 0.085f, medial);
                    Vector3 limb = OutwardCorrection(&surface, &innerSurface, p, axis, outer, clearance, &adjacent);
                    centralWeight = SmoothRamp(hips.y - 0.15f, hips.y - 0.04f, p.y);
                    offset = Vector3Lerp(limb, OutwardCorrection(&surface, &innerSurface, p, trunk, 0.27f, clearance, &central), centralWeight);
                }
                else
                {
                    float t = Clamp((p.x - arm[side].x)/(hand[side].x - arm[side].x + (side ? 1e-5f : -1e-5f)), 0.0f, 1.0f);
                    Vector3 axis = Vector3Lerp(arm[side], hand[side], t);
                    axis.x = p.x;
                    float armX = fabsf(arm[side].x - hips.x);
                    float localX = fabsf(p.x - hips.x);
                    float armWeight = SmoothRamp(-0.055f, 0.080f, localX - armX);
                    centralWeight = 1.0f - armWeight;
                    float limit = p.y >= arm[side].y - 0.10f ? 0.265f : 0.29f;
                    Vector3 trunkPush = OutwardCorrection(&surface, &innerSurface, p, trunk, limit, clearance, &central);
                    Vector3 armPush = OutwardCorrection(&surface, &innerSurface, p, axis, 0.145f, clearance, &adjacent);
                    offset = Vector3Lerp(trunkPush, armPush, armWeight);

                    if (layeredSkirt && p.y < hips.y - 0.10f && localX < 0.42f)
                    {
                        Vector3 radial = Vector3Subtract(p, trunk);
                        float radius = Vector3Length(radial);
                        float hem = 1.0f - SmoothRamp(hips.y - 0.43f, hips.y - 0.10f, p.y);
                        float panel = SmoothRamp(0.065f, 0.13f, radius) *
                            (1.0f - SmoothRamp(0.32f, 0.42f, localX));
                        // Leave room at the hem for the trousers to bend between skirt chains.
                        offset = Vector3Add(offset, Vector3Scale(Vector3Normalize(radial), 0.044f * hem * panel));
                    }

                    // The shoulder cap has an upward-facing surface even where adjacent rings
                    // transition from the trunk axis to the arm axis.
                    if (fitShoulders && localX > 0.10f && p.y > arm[side].y - 0.17f)
                    {
                        const Vector3 down = {0.0f, -1.0f, 0.0f};
                        Vector3 top = {p.x, arm[side].y + 0.20f, p.z};
                        float garmentHit = Trace(&garmentSurface, top, down, 0.39f, NULL);
                        float bodyHit = Trace(&surface, top, down, 0.39f, &shoulder);
                        if (garmentHit < 0.39f && bodyHit < 0.39f)
                        {
                            float distanceFromTop = top.y - garmentHit - p.y;
                            float lift = Clamp(garmentHit - bodyHit + clearance, 0.0f, 0.115f);
                            float nearTop = 1.0f - SmoothRamp(0.006f, 0.11f, distanceFromTop);
                            float nearShoulder = SmoothRamp(0.10f, 0.18f, localX) *
                                (1.0f - SmoothRamp(armX + 0.15f, armX + 0.30f, localX));
                            offset.y += fmaxf(0.0f, lift - offset.y) * nearTop * nearShoulder;
                            shoulder.gap = p.y - (top.y - bodyHit);
                            shoulderWeight = nearTop * nearShoulder;
                        }
                    }
                }
            }
            if (mesh->boneIndices && mesh->boneWeights)
            {
                unsigned char *joints = &mesh->boneIndices[4*i];
                float *weights = &mesh->boneWeights[4*i];
                TransferContactWeights(&central, boneMap, clothBones, 0.92f * centralWeight, joints, weights);
                TransferContactWeights(&adjacent, boneMap, clothBones, 0.92f * (1.0f - centralWeight), joints, weights);
                TransferContactWeights(&shoulder, boneMap, clothBones, 0.72f * shoulderWeight, joints, weights);
            }
            p = Vector3Add(p, offset);
            mesh->vertices[3*i] = p.x;
            mesh->vertices[3*i + 1] = p.y;
            mesh->vertices[3*i + 2] = p.z;
            pushed += Vector3LengthSqr(offset) > 1e-8f;
        }
    }
    if (fitShoulders) FreeSurface(&garmentSurface);
    if (hasInnerLayer) FreeSurface(&innerSurface);
    FreeSurface(&surface);
    return pushed;
}

void GarmentFit_Unload(Model *fitted, const Mesh *sourceMeshes)
{
    for (int m = 0; m < fitted->meshCount; ++m)
        FreeFitGeometry(&fitted->meshes[m], &sourceMeshes[m]);
    CharacterModel_UnloadSkinnedClone(fitted);
}

Model GarmentFit_Create(Model body, Model source, Model innerLayer, ModularSlot slot, int *adjustedVertices)
{
    Model result = {0};
    if (!source.meshes || source.meshCount <= 0 || (size_t)source.meshCount > SIZE_MAX/sizeof(Mesh)) return result;
    Model scratch = source;
    scratch.meshes = calloc((size_t)source.meshCount, sizeof(*scratch.meshes));
    if (!scratch.meshes) return result;

    int prepared = 0;
    for (; prepared < source.meshCount; ++prepared)
    {
        const Mesh *original = &source.meshes[prepared];
        Mesh *mesh = &scratch.meshes[prepared];
        if (original->vertexCount < 0 || original->vertexCount > INT_MAX / (4 * (int)sizeof(float))) break;
        if (!RefineFitGeometry(original, mesh) && !CopyFitGeometry(original, mesh, original->vertexCount, 0, false)) break;
        if (original->animVertices) mesh->animVertices = mesh->vertices;
        if (original->animNormals) mesh->animNormals = mesh->normals;
    }
    if (prepared == source.meshCount)
    {
        *adjustedVertices = Conform(body, source, innerLayer, slot, scratch);
        if (*adjustedVertices >= 0) result = CharacterModel_CloneSkinnedModel(scratch);
    }
    if (!result.meshes)
        for (int m = 0; m < prepared; ++m) FreeFitGeometry(&scratch.meshes[m], &source.meshes[m]);
    free(scratch.meshes);
    return result;
}

static bool CoveredByLayer(const FitSurface *surface, Vector3 origin, Vector3 normal, float reach, float spacing)
{
    Vector3 tangent = Vector3Normalize(Vector3Perpendicular(normal));
    Vector3 bitangent = Vector3CrossProduct(normal, tangent);
    const Vector3 probes[] = {tangent, Vector3Negate(tangent), bitangent, Vector3Negate(bitangent)};
    for (int j = 0; j < 4; ++j)
    {
        Vector3 start = Vector3Add(origin, Vector3Scale(probes[j], spacing));
        if (!Occluded(surface, start, normal, reach)) return false;
    }
    return true;
}

static float CoveredSkinInset(const FitSurface *surface, Vector3 p, Vector3 normal, float layerRoom)
{
    const FitBounds bounds = surface->nodes[0].bounds;
    const float margin = 0.010f;
    const float reach = 0.120f;
    if (p.x < bounds.min.x + margin || p.x > bounds.max.x - margin ||
        p.y < bounds.min.y + margin || p.y > bounds.max.y - margin ||
        p.z < bounds.min.z + margin || p.z > bounds.max.z - margin) return 0.0f;

    float inset = fabsf(p.x) < 0.45f ? 0.052f : 0.038f;
    Vector3 origin = Vector3Subtract(p, Vector3Scale(normal, inset));
    float hit = Trace(surface, origin, normal, reach + inset, NULL);
    if (hit < 0.002f || hit >= reach + inset || !CoveredByLayer(surface, origin, normal, reach + inset, 0.016f))
        return 0.0f;

    float gap = hit - inset;
    float extra = Clamp(-gap, 0.0f, 0.019f);
    if (layerRoom > 0.0f && CoveredByLayer(surface, origin, normal, reach + inset, 0.026f))
        extra += layerRoom;
    return (0.033f + extra) * (1.0f - SmoothRamp(0.035f, reach, gap));
}

static float TrouserRoom(const FitSurface *surface, Vector3 p, float hipHeight)
{
    float bottom = surface->nodes[0].bounds.min.y;
    if (bottom >= hipHeight - 0.30f) return 0.0f;
    return 0.045f * SmoothRamp(bottom + 0.018f, bottom + 0.08f, p.y) *
        (1.0f - SmoothRamp(hipHeight - 0.13f, hipHeight - 0.07f, p.y));
}

static bool AccumulateClearance(Model body, Model garment, float *const clearance[], bool layers)
{
    FitSurface surface = {0};
    if (!BuildSurface(garment, &surface)) return false;
    float hipHeight = layers ? BonePosition(body, "Hips", (Vector3){0, 0.95f, 0}).y : 0.0f;
    for (int m = 0; m < body.meshCount; ++m)
    {
        const Mesh *mesh = &body.meshes[m];
        if (!mesh->vertices || !mesh->normals || !clearance[m]) continue;
        for (int i = 0; i < mesh->vertexCount; ++i)
        {
            Vector3 p = MeshVector(mesh->vertices, i);
            Vector3 n = MeshVector(mesh->normals, i);
            if (!FinitePoint(p) || !FinitePoint(n) || Vector3LengthSqr(n) < 0.5f) continue;
            float room = layers ? TrouserRoom(&surface, p, hipHeight) : 0.0f;
            clearance[m][i] = fmaxf(clearance[m][i], CoveredSkinInset(&surface, p, Vector3Normalize(n), room));
        }
    }
    FreeSurface(&surface);
    return true;
}

bool GarmentFit_AccumulateClearance(Model body, Model garment, float *const clearance[])
{
    return AccumulateClearance(body, garment, clearance, false);
}

bool GarmentFit_AccumulateRobeClearance(Model body, Model garment, float *const clearance[])
{
    return AccumulateClearance(body, garment, clearance, true);
}

static void BlendTrouserTuck(const Mesh *source, Mesh *mesh, float fadeStart)
{
    if (!mesh->indices || mesh->triangleCount <= 0 || mesh->triangleCount > INT_MAX/3) return;
    size_t bytes = (size_t)mesh->vertexCount * 3 * sizeof(float);
    float *previous = malloc(bytes);
    if (!previous) return;
    for (int pass = 0; pass < 5; ++pass)
    {
        memcpy(previous, mesh->vertices, bytes);
        for (int t = 0; t < mesh->triangleCount; ++t)
        {
            const unsigned short *face = &mesh->indices[3*t];
            for (int d = 0; d < 3; ++d)
            {
                int target = face[d];
                if (target >= mesh->vertexCount) continue;
                Vector3 p = MeshVector(source->vertices, target);
                if (p.y <= fadeStart) continue;
                float current = Vector3DistanceSqr(p, MeshVector(mesh->vertices, target));
                for (int e = 1; e <= 2; ++e)
                {
                    int neighbour = face[(d + e)%3];
                    if (neighbour >= mesh->vertexCount) continue;
                    Vector3 q = MeshVector(source->vertices, neighbour);
                    float distance = Vector3Distance(p, q);
                    if (distance >= 0.078f) continue;
                    Vector3 delta = Vector3Subtract(MeshVector(previous, neighbour), q);
                    float weight = 0.93f * (1.0f - SmoothRamp(0.020f, 0.078f, distance));
                    weight *= SmoothRamp(fadeStart, fadeStart + 0.09f, p.y);
                    delta = Vector3Scale(delta, weight);
                    float size = Vector3LengthSqr(delta);
                    if (size <= current) continue;
                    mesh->vertices[3*target] = p.x + delta.x;
                    mesh->vertices[3*target + 1] = p.y;
                    mesh->vertices[3*target + 2] = p.z + delta.z;
                    current = size;
                }
            }
        }
    }
    free(previous);
}

Model GarmentFit_CreateTuckedTrousers(Model body, Model trousers, Model robe, int *adjustedVertices)
{
    Model result = {0};
    *adjustedVertices = 0;
    if (!trousers.meshes || trousers.meshCount <= 0 || (size_t)trousers.meshCount > SIZE_MAX / sizeof(Mesh))
        return result;
    FitSurface skin = {0}, outer = {0};
    if (!BuildSurface(body, &skin)) return result;
    if (!BuildSurface(robe, &outer))
    {
        FreeSurface(&skin);
        return result;
    }

    Model scratch = trousers;
    scratch.meshes = calloc((size_t)trousers.meshCount, sizeof(*scratch.meshes));
    if (!scratch.meshes) goto done;
    const FitBounds bounds = outer.nodes[0].bounds;
    const float reach = 0.20f;
    Vector3 hips = BonePosition(body, "Hips", (Vector3){0, 0.95f, 0});
    bool longHem = bounds.min.y < hips.y - 0.30f;
    float fadeStart = bounds.min.y + (longHem ? -0.090f : 0.009f);
    float fadeEnd = bounds.min.y + (longHem ? 0.040f : 0.060f);
    Vector3 thigh[] = {
        BonePosition(body, "RightUpLeg", (Vector3){-0.10f, 0.90f, 0}),
        BonePosition(body, "LeftUpLeg", (Vector3){0.10f, 0.90f, 0})
    };
    Vector3 knee[] = {
        BonePosition(body, "RightLeg", (Vector3){-0.10f, 0.48f, 0}),
        BonePosition(body, "LeftLeg", (Vector3){0.10f, 0.48f, 0})
    };
    Vector3 foot[] = {
        BonePosition(body, "RightFoot", (Vector3){-0.10f, 0.08f, 0}),
        BonePosition(body, "LeftFoot", (Vector3){0.10f, 0.08f, 0})
    };
    int prepared = 0;
    for (; prepared < trousers.meshCount; ++prepared)
    {
        const Mesh *source = &trousers.meshes[prepared];
        Mesh *mesh = &scratch.meshes[prepared];
        *mesh = *source;
        if (mesh->vertexCount <= 0 || mesh->vertexCount > INT_MAX / (3 * (int)sizeof(float))) break;
        size_t count = (size_t)mesh->vertexCount * 3;
        mesh->vertices = CopyAttribute(source->vertices, count, count, sizeof(*mesh->vertices));
        if (source->vertices && !mesh->vertices) break;
        if (mesh->animVertices && mesh->vertices) mesh->animVertices = mesh->vertices;
        if (!mesh->vertices) continue;

        for (int i = 0; i < mesh->vertexCount; ++i)
        {
            Vector3 p = MeshVector(source->vertices, i);
            if (!FinitePoint(p) || p.y <= fadeStart || p.y >= bounds.max.y) continue;
            int side = p.x >= hips.x;
            Vector3 proximal = p.y >= knee[side].y ? thigh[side] : knee[side];
            Vector3 distal = p.y >= knee[side].y ? knee[side] : foot[side];
            float along = Clamp((proximal.y - p.y) / fmaxf(proximal.y - distal.y, 0.01f), 0.0f, 1.0f);
            Vector3 axis = Vector3Lerp(proximal, distal, along);
            float waist = SmoothRamp(hips.y - 0.14f, hips.y - 0.04f, p.y);
            axis = Vector3Lerp(axis, hips, waist);
            axis.y = p.y;
            Vector3 radial = Vector3Subtract(p, axis);
            float radius = Vector3Length(radial);
            if (radius < 0.02f) continue;
            // The leg axis stays stable on folded trousers whose fabric normals point along the leg.
            Vector3 normal = Vector3Scale(radial, 1.0f / radius);
            float inset = fminf(radius - 0.008f, 0.085f);
            Vector3 origin = Vector3Subtract(p, Vector3Scale(normal, inset));
            // A bend can bring fabric just below the bind-pose hem up against the skirt.
            // Test that band against the neighbouring covered section and fade toward the cuff.
            float lift = longHem ? fmaxf(0.0f, bounds.min.y + 0.047f - p.y) : 0.0f;
            origin.y += lift;
            float robeHit = Trace(&outer, origin, normal, reach, NULL);
            if (robeHit >= reach || !CoveredByLayer(&outer, origin, normal, reach, 0.012f)) continue;

            Vector3 outside = Vector3Add(p, Vector3Scale(normal, 0.010f));
            FitContact contact = {0};
            float skinHit = Trace(&skin, outside, Vector3Negate(normal), 0.12f, &contact);
            if (skinHit >= 0.12f) continue;

            // Leave a small gap to the skin and smooth the tuck into the hem and slit edges.
            bool insidePanel = CoveredByLayer(&outer, origin, normal, reach, 0.026f);
            float skinInset = 0.0f;
            Vector3 section = {p.x, p.y + lift, p.z};
            float room = TrouserRoom(&outer, section, hips.y);
            if (insidePanel && contact.triangle && contact.triangle->mesh->normals)
            {
                const FitTriangle *tri = contact.triangle;
                const float *normals = tri->mesh->normals;
                Vector3 n0 = Vector3Scale(MeshVector(normals, tri->vertices[0]), 1.0f - contact.u - contact.v);
                Vector3 n1 = Vector3Scale(MeshVector(normals, tri->vertices[1]), contact.u);
                Vector3 n2 = Vector3Scale(MeshVector(normals, tri->vertices[2]), contact.v);
                Vector3 skinNormal = Vector3Normalize(Vector3Add(n0, Vector3Add(n1, n2)));
                Vector3 skinPoint = Vector3Subtract(outside, Vector3Scale(normal, skinHit));
                float alignment = fmaxf(0.0f, Vector3DotProduct(normal, skinNormal));
                skinInset = CoveredSkinInset(&outer, skinPoint, skinNormal, room) * alignment;
            }
            // A wrap that also covers the far side of this leg can accept a deeper tuck.
            // A slit or open hem only gets the skin-gap correction above.
            axis.y += lift;
            if (insidePanel && room > 0.0f && Occluded(&outer, axis, Vector3Negate(normal), 0.25f))
                skinInset = fmaxf(skinInset, room + (lift > 0.0f ? 0.020f : 0.040f));
            float available = Clamp(skinHit - 0.016f + skinInset, 0.0f, fminf(0.12f, radius - 0.015f));
            float hem = SmoothRamp(fadeStart, fadeEnd, p.y);
            float edge = insidePanel ? 1.0f : 0.60f;
            float gap = 1.0f - SmoothRamp(0.08f, reach, robeHit);
            float amount = available * hem * edge * gap;
            if (amount <= 0.001f) continue;
            p = Vector3Subtract(p, Vector3Scale(normal, amount));
            mesh->vertices[3*i] = p.x;
            mesh->vertices[3*i + 1] = p.y;
            mesh->vertices[3*i + 2] = p.z;
            ++*adjustedVertices;
        }
        if (longHem) BlendTrouserTuck(source, mesh, fadeStart);
    }

    if (prepared == trousers.meshCount && *adjustedVertices > 0)
        result = CharacterModel_CloneSkinnedModel(scratch);
    if (!result.meshes)
        for (int m = 0; m < prepared; ++m) free(scratch.meshes[m].vertices);
    free(scratch.meshes);

done:
    FreeSurface(&outer);
    FreeSurface(&skin);
    return result;
}
