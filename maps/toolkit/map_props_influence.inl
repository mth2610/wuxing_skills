// Immutable point-query grid. Cells store source IDs in authoring order.
typedef struct {
    double minX, minZ, maxX, maxZ;
} InfluenceBounds;

typedef struct {
    const void *source;
    int count;
    int side;
    InfluenceBounds bounds;
    double invX, invZ;
    unsigned int *offsets;
    int *ids;
} InfluenceIndex;

typedef bool (*InfluenceBoundsFn)(const void *source, int id, InfluenceBounds *bounds);

static void Influence_Clear(InfluenceIndex *index)
{
    RL_FREE(index->ids);
    RL_FREE(index->offsets);
    *index = (InfluenceIndex){0};
}

static bool Influence_ValidBounds(InfluenceBounds b)
{
    return isfinite(b.minX) && isfinite(b.minZ) &&
           isfinite(b.maxX) && isfinite(b.maxZ) &&
           b.minX <= b.maxX && b.minZ <= b.maxZ;
}

static int Influence_Cell(double value, double origin, double inv, int side)
{
    const double cell = (value - origin) * inv;
    return cell <= 0.0 ? 0 : (cell >= side ? side - 1 : (int)cell);
}

static bool Influence_Build(InfluenceIndex *index, const void *source, int count,
                            int side, const InfluenceBounds *domain,
                            InfluenceBoundsFn getBounds, unsigned int maxRefs)
{
    Influence_Clear(index);
    if (!source || count <= 0 || side < 1 || side > 128) return false;

    InfluenceBounds world = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    if (domain) world = *domain;
    else for (int id = 0; id < count; ++id)
    {
        InfluenceBounds b;
        if (!getBounds(source, id, &b)) continue;
        if (!Influence_ValidBounds(b)) return false;
        world.minX = fmin(world.minX, b.minX);
        world.minZ = fmin(world.minZ, b.minZ);
        world.maxX = fmax(world.maxX, b.maxX);
        world.maxZ = fmax(world.maxZ, b.maxZ);
    }
    if (!Influence_ValidBounds(world) || world.minX == world.maxX ||
        world.minZ == world.maxZ) return false;

    InfluenceIndex next = {
        .source = source, .count = count, .side = side, .bounds = world,
        .invX = side / (world.maxX - world.minX),
        .invZ = side / (world.maxZ - world.minZ)
    };
    if (!isfinite(next.invX) || !isfinite(next.invZ) ||
        next.invX <= 0.0 || next.invZ <= 0.0) return false;
    const int cells = side * side;
    next.offsets = RL_CALLOC((size_t)cells + 1u, sizeof(*next.offsets));
    if (!next.offsets) return false;

    unsigned int refs = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int id = 0; id < count; ++id)
        {
            InfluenceBounds b;
            if (!getBounds(source, id, &b)) continue;
            if (!Influence_ValidBounds(b)) goto fail;
            if (b.maxX < world.minX || b.minX > world.maxX ||
                b.maxZ < world.minZ || b.minZ > world.maxZ) continue;
            const int x0 = Influence_Cell(b.minX, world.minX, next.invX, side);
            const int x1 = Influence_Cell(b.maxX, world.minX, next.invX, side);
            const int z0 = Influence_Cell(b.minZ, world.minZ, next.invZ, side);
            const int z1 = Influence_Cell(b.maxZ, world.minZ, next.invZ, side);
            if (pass == 0)
            {
                const unsigned int add = (unsigned int)((x1 - x0 + 1) * (z1 - z0 + 1));
                if (add > maxRefs - refs) goto fail;
                refs += add;
                for (int z = z0; z <= z1; ++z)
                    for (int x = x0; x <= x1; ++x) ++next.offsets[z * side + x + 1];
            }
            else
            {
                for (int z = z0; z <= z1; ++z)
                    for (int x = x0; x <= x1; ++x) next.ids[next.offsets[z * side + x]++] = id;
            }
        }
        if (pass == 0)
        {
            for (int cell = 0; cell < cells; ++cell)
                next.offsets[cell + 1] += next.offsets[cell];
            if (!refs) break;
            if ((size_t)refs > SIZE_MAX / sizeof(*next.ids)) goto fail;
            next.ids = RL_MALLOC((size_t)refs * sizeof(*next.ids));
            if (!next.ids) goto fail;
        }
        else
        {
            for (int cell = cells; cell > 0; --cell)
                next.offsets[cell] = next.offsets[cell - 1];
            next.offsets[0] = 0;
        }
    }
    *index = next;
    return true;

fail:
    Influence_Clear(&next);
    return false;
}

// A NULL list with a positive count requests a brute-force scan. A clipped
// domain covers only part of the source array, so queries outside it scan too.
static const int *Influence_Query(const InfluenceIndex *index, const void *source,
                                  int count, float x, float z, bool clipped, int *candidateCount)
{
    *candidateCount = count;
    if (!index->offsets || index->source != source || index->count != count ||
        !isfinite(x) || !isfinite(z)) return NULL;
    const InfluenceBounds b = index->bounds;
    if (x < b.minX || x > b.maxX || z < b.minZ || z > b.maxZ)
    {
        if (!clipped) *candidateCount = 0;
        return NULL;
    }
    const int cx = Influence_Cell(x, b.minX, index->invX, index->side);
    const int cz = Influence_Cell(z, b.minZ, index->invZ, index->side);
    const int cell = cz * index->side + cx;
    const unsigned int start = index->offsets[cell];
    *candidateCount = (int)(index->offsets[cell + 1] - start);
    return *candidateCount ? index->ids + start : NULL;
}
