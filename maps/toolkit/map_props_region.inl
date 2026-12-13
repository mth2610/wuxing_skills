// Generalized Regional Elevation DEM Tiles (LKDEM1 loader, stitched axis grid, frustum/distance tile culling)
// Included into map_props.c — not a standalone compilation unit.

static uint32_t MapRegion_ReadU32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static float MapRegion_ReadF32(const unsigned char *p)
{
    const uint32_t bits = MapRegion_ReadU32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static int MapRegion_AxisInterval(const float *points, int count, float value)
{
    int first = 0;
    int last = count - 1;
    while (last - first > 1) {
        const int center = (first + last) / 2;
        if (value < points[center]) last = center;
        else first = center;
    }
    return first;
}

static float *MapRegion_CreateStitchedAxis(float minVal, float step, int count,
                                           float localMin, float localStep, int localCount, int *outCount)
{
    float *axis = (float *)MemAlloc((unsigned int)(count + localCount) * sizeof(float));
    if (!axis) return NULL;
    const float localMax = localMin + (float)(localCount - 1) * localStep;
    int cursor = 0;
    for (int i = 0; i < count && minVal + (float)i * step < localMin; ++i)
        axis[cursor++] = minVal + (float)i * step;
    for (int i = 0; i < localCount; ++i)
        axis[cursor++] = localMin + (float)i * localStep;
    for (int i = 0; i < count; ++i) {
        const float coordinate = minVal + (float)i * step;
        if (coordinate > localMax) axis[cursor++] = coordinate;
    }
    *outCount = cursor;
    return axis;
}

bool MapProp_LoadRegionElevation(MapRegionTerrain *region, const char *path,
                                 float minStep, float localMinX, float localMinZ,
                                 float localMaxX, float localMaxZ)
{
    if (!region || !path || !path[0]) return false;
    MapProp_UnloadRegionTerrain(region);
    enum { DEM_EDGE_LIMIT = 1025 };
    int size = 0;
    unsigned char *data = LoadFileData(path, &size);
    if (!data) return false;
    if (size < 32 || memcmp(data, "LKDEM1\0\0", 8) != 0) {
        UnloadFileData(data);
        return false;
    }
    const uint32_t cols = MapRegion_ReadU32(data + 8);
    const uint32_t rows = MapRegion_ReadU32(data + 12);
    const float minX = MapRegion_ReadF32(data + 16);
    const float minZ = MapRegion_ReadF32(data + 20);
    const float stepX = MapRegion_ReadF32(data + 24);
    const float stepZ = MapRegion_ReadF32(data + 28);
    if (cols < 2 || cols > DEM_EDGE_LIMIT || rows < 2 || rows > DEM_EDGE_LIMIT ||
        (size_t)size != 32u + 4u * (size_t)cols * (size_t)rows ||
        !isfinite(minX) || !isfinite(minZ) || !isfinite(stepX) || !isfinite(stepZ) ||
        stepX < minStep || stepZ < minStep || minX > localMinX || minZ > localMinZ ||
        minX + (float)(cols - 1) * stepX < localMaxX || minZ + (float)(rows - 1) * stepZ < localMaxZ) {
        UnloadFileData(data);
        return false;
    }
    float *heights = (float *)MemAlloc((unsigned int)(cols * rows) * sizeof(float));
    if (!heights) {
        UnloadFileData(data);
        return false;
    }
    for (uint32_t i = 0; i < cols * rows; ++i) {
        heights[i] = MapRegion_ReadF32(data + 32u + 4u * i);
        if (!isfinite(heights[i])) {
            MemFree(heights);
            UnloadFileData(data);
            return false;
        }
    }
    UnloadFileData(data);
    region->heights = heights;
    region->cols = (int)cols;
    region->rows = (int)rows;
    region->minX = minX;
    region->minZ = minZ;
    region->stepX = stepX;
    region->stepZ = stepZ;
    return true;
}

float MapProp_SampleRegionHeight(const MapRegionTerrain *region, float x, float z)
{
    if (!region || !region->heights || region->cols < 2 || region->rows < 2) return 0.0f;
    const float u = Clamp((x - region->minX) / region->stepX, 0.0f, (float)(region->cols - 1));
    const float v = Clamp((z - region->minZ) / region->stepZ, 0.0f, (float)(region->rows - 1));
    const int c = (int)fminf(floorf(u), (float)(region->cols - 2));
    const int r = (int)fminf(floorf(v), (float)(region->rows - 2));
    const float *h = region->heights + r * region->cols + c;
    const float north = Lerp(h[0], h[1], u - (float)c);
    const float south = Lerp(h[region->cols], h[region->cols + 1], u - (float)c);
    return Lerp(north, south, v - (float)r);
}

bool MapProp_SampleRegionSurface(const MapRegionTerrain *region,
                                 float localMinX, float localMinZ, float localStep,
                                 int localCols, int localRows,
                                 float (*heightFn)(float x, float z, void *ctx), void *ctx,
                                 float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    if (!heightFn) return false;
    const float localMaxX = localMinX + (float)(localCols - 1) * localStep;
    const float localMaxZ = localMinZ + (float)(localRows - 1) * localStep;
    const float u = Clamp((x - localMinX) / localStep, 0.0f, (float)(localCols - 1));
    const float v = Clamp((z - localMinZ) / localStep, 0.0f, (float)(localRows - 1));
    const int column = (int)fminf(floorf(u), (float)(localCols - 2));
    const int row = (int)fminf(floorf(v), (float)(localRows - 2));
    float x0 = localMinX + (float)column * localStep;
    float z0 = localMinZ + (float)row * localStep;
    float stepX = localStep;
    float stepZ = localStep;
    if (region && region->meshX && region->meshZ &&
        (x < localMinX || x > localMaxX || z < localMinZ || z > localMaxZ)) {
        const int col = MapRegion_AxisInterval(region->meshX, region->meshCols, x);
        const int line = MapRegion_AxisInterval(region->meshZ, region->meshRows, z);
        x0 = region->meshX[col];
        z0 = region->meshZ[line];
        stepX = region->meshX[col + 1] - x0;
        stepZ = region->meshZ[line + 1] - z0;
    }
    const float fx = Clamp((x - x0) / stepX, 0.0f, 1.0f);
    const float fz = Clamp((z - z0) / stepZ, 0.0f, 1.0f);
    float y, dx, dz;
    if (fx + fz <= 1.0f) {
        const float origin = heightFn(x0, z0, ctx);
        dx = heightFn(x0 + stepX, z0, ctx) - origin;
        dz = heightFn(x0, z0 + stepZ, ctx) - origin;
        y = origin + fx * dx + fz * dz;
    } else {
        const float corner = heightFn(x0 + stepX, z0 + stepZ, ctx);
        dx = corner - heightFn(x0, z0 + stepZ, ctx);
        dz = corner - heightFn(x0 + stepX, z0, ctx);
        y = corner + (fx - 1.0f) * dx + (fz - 1.0f) * dz;
    }
    if (outPosition) *outPosition = (Vector3){x, y, z};
    if (outNormal) *outNormal = Vector3Normalize((Vector3){-dx / stepX, 1.0f, -dz / stepZ});
    return true;
}

bool MapProp_BuildRegionTiles(MapRegionTerrain *region,
                              float localMinX, float localMinZ, float localStep,
                              int localCols, int localRows, int tileCells,
                              Model (*buildMeshFn)(const float *xs, int cols, const float *zs, int rows, void *ctx),
                              void *ctx)
{
    if (!region || !region->heights || !buildMeshFn || tileCells < 4) return false;
    const float localMaxX = localMinX + (float)(localCols - 1) * localStep;
    const float localMaxZ = localMinZ + (float)(localRows - 1) * localStep;

    region->meshX = MapRegion_CreateStitchedAxis(region->minX, region->stepX, region->cols,
                                                 localMinX, localStep, localCols, &region->meshCols);
    region->meshZ = MapRegion_CreateStitchedAxis(region->minZ, region->stepZ, region->rows,
                                                 localMinZ, localStep, localRows, &region->meshRows);
    if (!region->meshX || !region->meshZ) return false;

    const int colTiles = (region->meshCols - 2) / tileCells + 1;
    const int rowTiles = (region->meshRows - 2) / tileCells + 1;
    region->tiles = (MapRegionTile *)MemAlloc((unsigned int)(colTiles * rowTiles) * sizeof(MapRegionTile));
    if (!region->tiles) return false;
    region->tileCount = 0;

    for (int r = 0; r < region->meshRows - 1; r += tileCells) {
        for (int c = 0; c < region->meshCols - 1; c += tileCells) {
            const int width = (int)fminf((float)(tileCells + 1), (float)(region->meshCols - c));
            const int height = (int)fminf((float)(tileCells + 1), (float)(region->meshRows - r));
            const float *xs = region->meshX + c;
            const float *zs = region->meshZ + r;
            const bool insideLocal =
                xs[0] >= localMinX && xs[0] <= localMaxX && zs[0] >= localMinZ && zs[0] <= localMaxZ &&
                xs[width - 1] >= localMinX && xs[width - 1] <= localMaxX &&
                zs[height - 1] >= localMinZ && zs[height - 1] <= localMaxZ;
            if (insideLocal) continue;
            Model model = buildMeshFn(xs, width, zs, height, ctx);
            if (model.meshCount == 0) return false;
            region->tiles[region->tileCount++] = (MapRegionTile){
                .model = model,
                .minX = xs[0], .minZ = zs[0],
                .maxX = xs[width - 1], .maxZ = zs[height - 1],
                .bounds = GetMeshBoundingBox(model.meshes[0]),
            };
        }
    }
    return true;
}

void MapProp_DrawRegionTiles(const MapRegionTerrain *region, Vector3 eye, float maxDrawDistance,
                             Color tint, Shader shader, Texture2D diffuseOverride)
{
    if (!region || region->tileCount <= 0 || !region->tiles) return;
    const float maxDistSq = maxDrawDistance * maxDrawDistance;
    for (int i = 0; i < region->tileCount; ++i) {
        const MapRegionTile *tile = &region->tiles[i];
        const float dx = eye.x - Clamp(eye.x, tile->minX, tile->maxX);
        const float dz = eye.z - Clamp(eye.z, tile->minZ, tile->maxZ);
        if (dx * dx + dz * dz >= maxDistSq || !MapProp_IsBoxVisible(tile->bounds)) continue;
        MapSurface_DrawModel(tile->model, tint, shader, diffuseOverride);
    }
}

void MapProp_UnloadRegionTerrain(MapRegionTerrain *region)
{
    if (!region) return;
    for (int i = 0; i < region->tileCount; ++i) {
        if (region->tiles[i].model.meshCount > 0)
            UnloadModel(region->tiles[i].model);
    }
    MemFree(region->tiles);
    MemFree(region->meshX);
    MemFree(region->meshZ);
    MemFree(region->heights);
    *region = (MapRegionTerrain){0};
}
