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
    // Subdivide regional DEM axis to step/4 (e.g. 7.5m) within 270m of the local grid so
    // near-village river bends, capes, and opposite-bank shorelines curve smoothly instead of
    // slicing at coarse 30m DEM corners.
    const float refineSpan = 270.0f;
    const float localMax = localMin + (float)(localCount - 1) * localStep;
    const float refineMin = localMin - refineSpan;
    const float refineMax = localMax + refineSpan;
    const int extraCap = (int)(2.0f * refineSpan / fmaxf(step * 0.25f, 1.0f)) + 32;
    float *axis = (float *)MemAlloc((unsigned int)(count + localCount + extraCap) * sizeof(float));
    if (!axis) return NULL;
    int cursor = 0;
    for (int i = 0; i < count; ++i) {
        const float c0 = minVal + (float)i * step;
        if (c0 >= localMin) break;
        axis[cursor++] = c0;
        if (c0 >= refineMin) {
            for (int sub = 1; sub < 4; ++sub) {
                const float cs = c0 + step * ((float)sub * 0.25f);
                if (cs < localMin - 0.15f) axis[cursor++] = cs;
            }
        }
    }
    for (int i = 0; i < localCount; ++i)
        axis[cursor++] = localMin + (float)i * localStep;
    // Subdivide the gap between localMax and the first coarse DEM line > localMax if wide
    float prevOut = localMax;
    for (int i = 0; i < count; ++i) {
        const float coordinate = minVal + (float)i * step;
        if (coordinate <= localMax) continue;
        if (prevOut < refineMax) {
            const float span = coordinate - prevOut;
            const int divs = (span > step * 0.35f) ? (int)ceilf(span / (step * 0.25f)) : 1;
            for (int sub = 1; sub < divs; ++sub) {
                const float cs = prevOut + span * ((float)sub / (float)divs);
                if (cs > prevOut + 0.15f && cs < coordinate - 0.15f) axis[cursor++] = cs;
            }
        }
        axis[cursor++] = coordinate;
        prevOut = coordinate;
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

static int MapRegion_DecimateAxis(const float *src, int srcCount, float minStep,
                                  float *dst, int dstCap)
{
    if (srcCount <= 2 || dstCap < 2) {
        for (int i = 0; i < srcCount && i < dstCap; ++i) dst[i] = src[i];
        return srcCount < dstCap ? srcCount : dstCap;
    }
    int n = 0;
    dst[n++] = src[0];
    float last = src[0];
    for (int i = 1; i < srcCount - 1 && n < dstCap - 1; ++i) {
        if (src[i] - last >= minStep && src[srcCount - 1] - src[i] >= minStep * 0.5f) {
            dst[n++] = src[i];
            last = src[i];
        }
    }
    dst[n++] = src[srcCount - 1];
    return n;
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

    float *coarseX = (float *)MemAlloc((unsigned int)(tileCells + 2) * sizeof(float));
    float *coarseZ = (float *)MemAlloc((unsigned int)(tileCells + 2) * sizeof(float));
    const float coarseMinX = fmaxf(region->stepX * 0.95f, 24.0f);
    const float coarseMinZ = fmaxf(region->stepZ * 0.95f, 24.0f);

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
            // Tiles outside the near-village refined collar inherit 2.5m/7.5m stitched lines
            // along one axis from the global grid, producing long sub-pixel sliver triangles
            // at mountain ranges. Build a coarse 30m/60m distant LOD model for tiles beyond
            // 380m from the camera (retaining exact tile corner/outer extents).
            const bool touchesLocal =
                xs[width - 1] >= localMinX - 1.0f && xs[0] <= localMaxX + 1.0f &&
                zs[height - 1] >= localMinZ - 1.0f && zs[0] <= localMaxZ + 1.0f;
            Model model = buildMeshFn(xs, width, zs, height, ctx);
            if (model.meshCount == 0) {
                MemFree(coarseX);
                MemFree(coarseZ);
                return false;
            }
            Model coarseModel = {0};
            if (!touchesLocal && coarseX && coarseZ) {
                const float spanX = xs[width - 1] - xs[0];
                const float spanZ = zs[height - 1] - zs[0];
                const float stepGoalX = (spanX > 600.0f) ? fmaxf(coarseMinX * 2.0f, 60.0f) : coarseMinX;
                const float stepGoalZ = (spanZ > 600.0f) ? fmaxf(coarseMinZ * 2.0f, 60.0f) : coarseMinZ;
                const int cw = MapRegion_DecimateAxis(xs, width, stepGoalX, coarseX, tileCells + 2);
                const int ch = MapRegion_DecimateAxis(zs, height, stepGoalZ, coarseZ, tileCells + 2);
                if (cw * ch * 2 < width * height) {
                    coarseModel = buildMeshFn(coarseX, cw, coarseZ, ch, ctx);
                }
            }
            region->tiles[region->tileCount++] = (MapRegionTile){
                .model = model,
                .coarseModel = coarseModel,
                .minX = xs[0], .minZ = zs[0],
                .maxX = xs[width - 1], .maxZ = zs[height - 1],
                .bounds = GetMeshBoundingBox(model.meshes[0]),
            };
        }
    }
    MemFree(coarseX);
    MemFree(coarseZ);
    return true;
}

static Texture2D s_activeRegionMacroTex = {0};
static unsigned int s_regionMacroLocShaderId = 0;
static int s_regionMacroLocBounds = -1;
static int s_regionMacroLocHas = -1;
static int s_regionMacroLocWaterY = -1;

static float Region_SampleHeightFast(const MapRegionTerrain *region, float x, float z)
{
    const float u = Clamp((x - region->minX) / region->stepX, 0.0f, (float)(region->cols - 1));
    const float v = Clamp((z - region->minZ) / region->stepZ, 0.0f, (float)(region->rows - 1));
    const int c = (int)fminf(floorf(u), (float)(region->cols - 2));
    const int r = (int)fminf(floorf(v), (float)(region->rows - 2));
    const float fu = u - (float)c;
    const float fv = v - (float)r;
    const float *h = region->heights + r * region->cols + c;
    const float n = h[0] + (h[1] - h[0]) * fu;
    const float s = h[region->cols] + (h[region->cols + 1] - h[region->cols]) * fu;
    return n + (s - n) * fv;
}

void MapProp_UpdateRegionHorizonShadow(MapRegionTerrain *region, Vector3 sunToLight)
{
    if (!region || !region->heights || !region->macroBaseRgba || region->macroTex.id == 0 ||
        region->macroW < 4 || region->macroH < 4)
        return;

    const float len = Vector3Length(sunToLight);
    if (len < 1e-5f) return;
    sunToLight = Vector3Scale(sunToLight, 1.0f / len);
    if (region->macroReady && Vector3DotProduct(sunToLight, region->macroLastSunDir) > 0.9994f)
        return;
    region->macroLastSunDir = sunToLight;

    const int w = region->macroW;
    const int h = region->macroH;
    const float spanX = (float)(region->cols - 1) * region->stepX;
    const float spanZ = (float)(region->rows - 1) * region->stepZ;
    const float horizLen = hypotf(sunToLight.x, sunToLight.z);
    const bool daySun = (sunToLight.y > 0.025f && horizLen > 1e-4f);

    if (!daySun)
    {
        // Soft ambient moonlight occlusion when sun is at/below horizon
        for (int i = 0; i < w * h; ++i)
            region->macroBaseRgba[i * 4 + 2] = 178u;
        UpdateTexture(region->macroTex, region->macroBaseRgba);
        region->macroReady = true;
        return;
    }

    const float dirX = sunToLight.x / horizLen;
    const float dirZ = sunToLight.z / horizLen;
    const float sunSlope = sunToLight.y / horizLen;
    const float maxX = region->minX + spanX;
    const float maxZ = region->minZ + spanZ;

    // 18 exponentially spaced raymarch steps from 36m out to ~2750m capture both
    // local foothill ridges and mountain-on-mountain distant range shadows.
    enum { HORIZON_STEPS = 18 };
    float stepD[HORIZON_STEPS];
    float invStepD[HORIZON_STEPS];
    float d = 36.0f;
    for (int s = 0; s < HORIZON_STEPS; ++s)
    {
        stepD[s] = d;
        invStepD[s] = 1.0f / d;
        d *= 1.29f;
    }

    const float invW = 1.0f / (float)(w - 1);
    const float invH = 1.0f / (float)(h - 1);
    for (int y = 0; y < h; ++y)
    {
        const float wz = region->minZ + ((float)y * invH) * spanZ;
        unsigned char *rowPtr = region->macroBaseRgba + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; ++x)
        {
            const float wx = region->minX + ((float)x * invW) * spanX;
            const float h0 = Region_SampleHeightFast(region, wx, wz);
            float maxSlope = -1.0f;
            for (int s = 0; s < HORIZON_STEPS; ++s)
            {
                const float sx = wx + dirX * stepD[s];
                const float sz = wz + dirZ * stepD[s];
                if (sx < region->minX || sx > maxX || sz < region->minZ || sz > maxZ)
                    break;
                const float hs = Region_SampleHeightFast(region, sx, sz);
                const float sl = (hs - h0) * invStepD[s];
                if (sl > maxSlope)
                {
                    maxSlope = sl;
                    if (maxSlope > sunSlope + 0.14f)
                        break; // Already deeply occluded; early out
                }
            }
            const float t = Clamp((sunSlope - maxSlope + 0.06f) / 0.17f, 0.0f, 1.0f);
            const float smoothVis = t * t * (3.0f - 2.0f * t);
            const float shadowVal = 0.24f + 0.76f * smoothVis;
            rowPtr[x * 4 + 2] = (unsigned char)Clamp(shadowVal * 255.0f + 0.5f, 0.0f, 255.0f);
        }
    }

    UpdateTexture(region->macroTex, region->macroBaseRgba);
    region->macroReady = true;
}

void MapProp_BakeRegionMacroMap(MapRegionTerrain *region,
                                float (*canopyFn)(float x, float z, float y, Vector3 normal, void *ctx),
                                void *ctx, Vector3 sunToLight)
{
    if (!region || !region->heights || region->cols < 2 || region->rows < 2)
        return;

    if (region->macroTex.id != 0) { UnloadTexture(region->macroTex); region->macroTex = (Texture2D){0}; }
    if (region->macroBaseRgba) { MemFree(region->macroBaseRgba); region->macroBaseRgba = NULL; }
    region->macroReady = false;

    const int dim = (GfxQuality_Get() >= GFX_HIGH) ? 512 : 256;
    unsigned char *rgba = (unsigned char *)MemAlloc((unsigned int)(dim * dim * 4));
    if (!rgba) return;

    const float spanX = (float)(region->cols - 1) * region->stepX;
    const float spanZ = (float)(region->rows - 1) * region->stepZ;
    const float invDim = 1.0f / (float)(dim - 1);
    const float dStep = fmaxf(region->stepX * 0.65f, 16.0f);
    const float inv2Step = 1.0f / (2.0f * dStep);

    for (int y = 0; y < dim; ++y)
    {
        const float wz = region->minZ + ((float)y * invDim) * spanZ;
        unsigned char *rowPtr = rgba + (size_t)y * (size_t)dim * 4u;
        for (int x = 0; x < dim; ++x)
        {
            const float wx = region->minX + ((float)x * invDim) * spanX;
            const float hC = Region_SampleHeightFast(region, wx, wz);
            // Smooth 3x3 Sobel normal over DEM suppresses 30m grid faceting on distant cones
            const float hL = Region_SampleHeightFast(region, wx - dStep, wz);
            const float hR = Region_SampleHeightFast(region, wx + dStep, wz);
            const float hU = Region_SampleHeightFast(region, wx, wz - dStep);
            const float hD = Region_SampleHeightFast(region, wx, wz + dStep);
            const float hUL = Region_SampleHeightFast(region, wx - dStep, wz - dStep);
            const float hUR = Region_SampleHeightFast(region, wx + dStep, wz - dStep);
            const float hDL = Region_SampleHeightFast(region, wx - dStep, wz + dStep);
            const float hDR = Region_SampleHeightFast(region, wx + dStep, wz + dStep);

            const float gx = ((hUR + 2.0f * hR + hDR) - (hUL + 2.0f * hL + hDL)) * (0.25f * inv2Step);
            const float gz = ((hDL + 2.0f * hD + hDR) - (hUL + 2.0f * hU + hUR)) * (0.25f * inv2Step);
            const Vector3 n = Vector3Normalize((Vector3){-gx, 1.0f, -gz});
            const float canopy = canopyFn ? Clamp(canopyFn(wx, wz, hC, n, ctx), 0.0f, 1.0f) : 0.0f;

            rowPtr[x * 4 + 0] = (unsigned char)Clamp((n.x * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f);
            rowPtr[x * 4 + 1] = (unsigned char)Clamp((n.z * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f);
            rowPtr[x * 4 + 2] = 255u;
            rowPtr[x * 4 + 3] = (unsigned char)Clamp(canopy * 255.0f + 0.5f, 0.0f, 255.0f);
        }
    }

    Image img = {
        .data = rgba,
        .width = dim,
        .height = dim,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    region->macroTex = LoadTextureFromImage(img);
    if (region->macroTex.id == 0)
    {
        MemFree(rgba);
        return;
    }
    SetTextureFilter(region->macroTex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(region->macroTex, TEXTURE_WRAP_CLAMP);
    region->macroBaseRgba = rgba;
    region->macroW = dim;
    region->macroH = dim;
    region->macroLastSunDir = (Vector3){0.0f, 0.0f, 0.0f};
    MapProp_UpdateRegionHorizonShadow(region, sunToLight);
}

void MapProp_DrawRegionTiles(const MapRegionTerrain *region, Vector3 eye, float maxDrawDistance,
                             Color tint, Shader shader, Texture2D diffuseOverride)
{
    if (!region || region->tileCount <= 0 || !region->tiles) return;
    const float maxDistSq = maxDrawDistance * maxDrawDistance;
    int stackOrder[256];
    float stackDist[256];
    int *order = (region->tileCount <= 256) ? stackOrder : (int *)MemAlloc((unsigned int)region->tileCount * sizeof(int));
    float *dists = (region->tileCount <= 256) ? stackDist : (float *)MemAlloc((unsigned int)region->tileCount * sizeof(float));
    int visCount = 0;
    for (int i = 0; i < region->tileCount; ++i) {
        const MapRegionTile *tile = &region->tiles[i];
        const float dx = eye.x - Clamp(eye.x, tile->minX, tile->maxX);
        const float dz = eye.z - Clamp(eye.z, tile->minZ, tile->maxZ);
        const float d2 = dx * dx + dz * dz;
        if (d2 >= maxDistSq || !MapProp_IsBoxVisible(tile->bounds)) continue;
        // Insertion sort front-to-back so closer hills Early-Z occlude distant mountains.
        int pos = visCount++;
        while (pos > 0 && dists[pos - 1] > d2) {
            dists[pos] = dists[pos - 1];
            order[pos] = order[pos - 1];
            pos--;
        }
        dists[pos] = d2;
        order[pos] = i;
    }
    const float coarseDistSq = 320.0f * 320.0f;
    if (visCount > 0) {
        if (!shader.id) {
            for (int v = 0; v < visCount; ++v) {
                const MapRegionTile *tile = &region->tiles[order[v]];
                const Model model = (dists[v] > coarseDistSq && tile->coarseModel.meshCount > 0)
                                        ? tile->coarseModel : tile->model;
                DrawModel(model, (Vector3){0}, 1.0f, tint);
            }
        } else {
            if (s_regionMacroLocShaderId != shader.id) {
                s_regionMacroLocBounds = GetShaderLocation(shader, "u_regionMacroBounds");
                s_regionMacroLocHas = GetShaderLocation(shader, "u_hasRegionMacro");
                s_regionMacroLocWaterY = GetShaderLocation(shader, "u_regionWaterY");
                s_regionMacroLocShaderId = shader.id;
            }
            const bool hasMacro = (region->macroReady && region->macroTex.id != 0);
            s_activeRegionMacroTex = hasMacro ? region->macroTex : (Texture2D){0};
            const float hasVal = hasMacro ? 1.0f : 0.0f;
            if (s_regionMacroLocHas >= 0)
                SetShaderValue(shader, s_regionMacroLocHas, &hasVal, SHADER_UNIFORM_FLOAT);
            if (s_regionMacroLocWaterY >= 0) {
                const float waterY = region->hasWaterLevel ? region->waterLevelY : -10000.0f;
                SetShaderValue(shader, s_regionMacroLocWaterY, &waterY, SHADER_UNIFORM_FLOAT);
            }
            if (hasMacro && s_regionMacroLocBounds >= 0) {
                const float spanX = fmaxf((float)(region->cols - 1) * region->stepX, 1.0f);
                const float spanZ = fmaxf((float)(region->rows - 1) * region->stepZ, 1.0f);
                const float bounds[4] = {region->minX, region->minZ, 1.0f / spanX, 1.0f / spanZ};
                SetShaderValue(shader, s_regionMacroLocBounds, bounds, SHADER_UNIFORM_VEC4);
            }
            const Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            MaterialMap maps[12] = {0};
            Material mat = {.shader = shader, .maps = maps};
            maps[MATERIAL_MAP_DIFFUSE].color = tint;
            if (diffuseOverride.id)
                maps[MATERIAL_MAP_DIFFUSE].texture = diffuseOverride;
            MapShadow_AttachMaterial(&mat);
            const Texture2D cloudNoise = Environment_GetCloudShadowFrame().noiseTexture;
            if (cloudNoise.id)
                maps[MATERIAL_MAP_METALNESS].texture = cloudNoise;
            maps[MATERIAL_MAP_ROUGHNESS].texture = hasMacro ? region->macroTex : fallback;
            for (int v = 0; v < visCount; ++v) {
                const MapRegionTile *tile = &region->tiles[order[v]];
                const Model model = (dists[v] > coarseDistSq && tile->coarseModel.meshCount > 0)
                                        ? tile->coarseModel : tile->model;
                for (int m = 0; m < model.meshCount; ++m) {
                    if (!diffuseOverride.id) {
                        const Material src = model.materials[model.meshMaterial[m]];
                        maps[MATERIAL_MAP_DIFFUSE].texture = src.maps[MATERIAL_MAP_DIFFUSE].texture;
                    }
                    DrawMesh(model.meshes[m], mat, model.transform);
                }
            }
        }
    }
    if (order != stackOrder) MemFree(order);
    if (dists != stackDist) MemFree(dists);
}

void MapProp_UnloadRegionTerrain(MapRegionTerrain *region)
{
    if (!region) return;
    if (s_activeRegionMacroTex.id != 0 && s_activeRegionMacroTex.id == region->macroTex.id)
        s_activeRegionMacroTex = (Texture2D){0};
    if (region->macroTex.id != 0)
        UnloadTexture(region->macroTex);
    MemFree(region->macroBaseRgba);
    for (int i = 0; i < region->tileCount; ++i) {
        if (region->tiles[i].model.meshCount > 0)
            UnloadModel(region->tiles[i].model);
        if (region->tiles[i].coarseModel.meshCount > 0)
            UnloadModel(region->tiles[i].coarseModel);
    }
    MemFree(region->tiles);
    MemFree(region->meshX);
    MemFree(region->meshZ);
    MemFree(region->heights);
    *region = (MapRegionTerrain){0};
}

// ============================================================================
// Multi-Patch High-Res Terrain Insets (Stitched to DEM Grid Lines)
// ============================================================================

bool MapProp_InitRegionPatch(MapRegionPatch *patch, float minX, float minZ,
                             float maxX, float maxZ, float step)
{
    if (!patch || step <= 0.1f || maxX <= minX || maxZ <= minZ) return false;
    *patch = (MapRegionPatch){0};
    const int cols = (int)roundf((maxX - minX) / step) + 1;
    const int rows = (int)roundf((maxZ - minZ) / step) + 1;
    if (cols < 2 || rows < 2 || (size_t)cols * (size_t)rows > 65535u) return false;
    patch->minX = minX;
    patch->minZ = minZ;
    patch->maxX = maxX;
    patch->maxZ = maxZ;
    patch->step = step;
    patch->cols = cols;
    patch->rows = rows;
    return true;
}

bool MapProp_BuildRegionPatchMesh(MapRegionPatch *patch, bool isProxy, float proxyStep,
                                  MapRegionMeshBuilderFn buildMeshFn, void *ctx)
{
    if (!patch || !buildMeshFn || patch->cols < 2 || patch->rows < 2) return false;
    const float useStep = isProxy ? fmaxf(proxyStep, patch->step) : patch->step;
    const int cols = isProxy ? ((int)roundf((patch->maxX - patch->minX) / useStep) + 1) : patch->cols;
    const int rows = isProxy ? ((int)roundf((patch->maxZ - patch->minZ) / useStep) + 1) : patch->rows;
    if (cols < 2 || rows < 2 || (size_t)cols * (size_t)rows > 65535u) return false;

    float *xs = (float *)MemAlloc((unsigned int)cols * sizeof(float));
    float *zs = (float *)MemAlloc((unsigned int)rows * sizeof(float));
    if (!xs || !zs) {
        MemFree(xs);
        MemFree(zs);
        return false;
    }
    for (int c = 0; c < cols; ++c)
        xs[c] = (c == cols - 1) ? patch->maxX : (patch->minX + (float)c * useStep);
    for (int r = 0; r < rows; ++r)
        zs[r] = (r == rows - 1) ? patch->maxZ : (patch->minZ + (float)r * useStep);

    Model built = buildMeshFn(xs, cols, zs, rows, ctx);
    MemFree(xs);
    MemFree(zs);
    if (built.meshCount <= 0) return false;

    if (isProxy) {
        if (patch->proxyReady && patch->proxyModel.meshCount > 0) UnloadModel(patch->proxyModel);
        patch->proxyModel = built;
        patch->proxyReady = true;
        if (!patch->ready) patch->bounds = GetMeshBoundingBox(built.meshes[0]);
    } else {
        if (patch->ready && patch->model.meshCount > 0) UnloadModel(patch->model);
        patch->model = built;
        patch->ready = true;
        patch->bounds = GetMeshBoundingBox(built.meshes[0]);
    }
    return true;
}

void MapProp_DrawRegionPatch(const MapRegionPatch *patch, Vector3 eye, float maxDrawDistance,
                             Color tint, Shader shader, Texture2D diffuseOverride)
{
    if (!patch) return;
    const Model *target = patch->ready ? &patch->model : (patch->proxyReady ? &patch->proxyModel : NULL);
    if (!target || target->meshCount <= 0) return;

    const float dx = eye.x - Clamp(eye.x, patch->minX, patch->maxX);
    const float dz = eye.z - Clamp(eye.z, patch->minZ, patch->maxZ);
    if (dx * dx + dz * dz >= maxDrawDistance * maxDrawDistance) return;
    if (!MapProp_IsBoxVisible(patch->bounds)) return;

    if (!shader.id) {
        DrawModel(*target, (Vector3){0}, 1.0f, tint);
        return;
    }
    const Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    MaterialMap maps[12] = {0};
    Material mat = {.shader = shader, .maps = maps};
    maps[MATERIAL_MAP_DIFFUSE].color = tint;
    if (diffuseOverride.id)
        maps[MATERIAL_MAP_DIFFUSE].texture = diffuseOverride;
    MapShadow_AttachMaterial(&mat);
    const Texture2D cloudNoise = Environment_GetCloudShadowFrame().noiseTexture;
    if (cloudNoise.id)
        maps[MATERIAL_MAP_METALNESS].texture = cloudNoise;
    maps[MATERIAL_MAP_ROUGHNESS].texture = (s_activeRegionMacroTex.id != 0) ? s_activeRegionMacroTex : fallback;
    for (int m = 0; m < target->meshCount; ++m) {
        if (!diffuseOverride.id) {
            const Material src = target->materials[target->meshMaterial[m]];
            maps[MATERIAL_MAP_DIFFUSE].texture = src.maps[MATERIAL_MAP_DIFFUSE].texture;
        }
        DrawMesh(target->meshes[m], mat, target->transform);
    }
}

bool MapProp_PointInsideRegionPatch(const MapRegionPatch *patch, float x, float z)
{
    if (!patch || patch->cols < 2 || patch->rows < 2) return false;
    return x >= patch->minX && x <= patch->maxX && z >= patch->minZ && z <= patch->maxZ;
}

bool MapProp_SampleRegionPatchSurface(const MapRegionPatch *patch,
                                      float (*heightFn)(float x, float z, void *ctx), void *ctx,
                                      float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    if (!patch || !heightFn || !MapProp_PointInsideRegionPatch(patch, x, z)) return false;
    const float u = Clamp((x - patch->minX) / patch->step, 0.0f, (float)(patch->cols - 1));
    const float v = Clamp((z - patch->minZ) / patch->step, 0.0f, (float)(patch->rows - 1));
    const int col = (int)fminf(floorf(u), (float)(patch->cols - 2));
    const int row = (int)fminf(floorf(v), (float)(patch->rows - 2));
    const float x0 = patch->minX + (float)col * patch->step;
    const float z0 = patch->minZ + (float)row * patch->step;
    const float fx = Clamp((x - x0) / patch->step, 0.0f, 1.0f);
    const float fz = Clamp((z - z0) / patch->step, 0.0f, 1.0f);
    float y, dx, dz;
    if (fx + fz <= 1.0f) {
        const float origin = heightFn(x0, z0, ctx);
        dx = heightFn(x0 + patch->step, z0, ctx) - origin;
        dz = heightFn(x0, z0 + patch->step, ctx) - origin;
        y = origin + fx * dx + fz * dz;
    } else {
        const float corner = heightFn(x0 + patch->step, z0 + patch->step, ctx);
        dx = corner - heightFn(x0, z0 + patch->step, ctx);
        dz = corner - heightFn(x0 + patch->step, z0, ctx);
        y = corner + (fx - 1.0f) * dx + (fz - 1.0f) * dz;
    }
    if (outPosition) *outPosition = (Vector3){x, y, z};
    if (outNormal) *outNormal = Vector3Normalize((Vector3){-dx / patch->step, 1.0f, -dz / patch->step});
    return true;
}

float MapProp_SnapRegionPatchBorderHeight(const MapRegionTerrain *region, const MapRegionPatch *patch,
                                          float x, float z,
                                          float (*heightFn)(float x, float z, void *ctx), void *ctx)
{
    if (!heightFn) return 0.0f;
    if (!region || !region->heights || !patch) return heightFn(x, z, ctx);
    const float eps = 0.05f;
    const bool onWestOrEast = (fabsf(x - patch->minX) <= eps || fabsf(x - patch->maxX) <= eps);
    const bool onNorthOrSouth = (fabsf(z - patch->minZ) <= eps || fabsf(z - patch->maxZ) <= eps);
    if (onWestOrEast && !onNorthOrSouth) {
        // Snap against the ACTUAL stitched region meshZ intervals (2.5m / 7.5m / 30m) rather than
        // coarse DEM stepZ so patches bordering stitched high-res rings never open chord cracks.
        if (region->meshZ && region->meshRows >= 2) {
            const int row = MapRegion_AxisInterval(region->meshZ, region->meshRows, z);
            const float z0 = region->meshZ[row];
            const float z1 = region->meshZ[row + 1];
            const float t = Clamp((z - z0) / fmaxf(z1 - z0, 1e-5f), 0.0f, 1.0f);
            return Lerp(heightFn(x, z0, ctx), heightFn(x, z1, ctx), t);
        }
        const float v = (z - region->minZ) / region->stepZ;
        const float z0 = region->minZ + floorf(v) * region->stepZ;
        const float z1 = z0 + region->stepZ;
        const float t = Clamp((z - z0) / region->stepZ, 0.0f, 1.0f);
        return Lerp(heightFn(x, z0, ctx), heightFn(x, z1, ctx), t);
    }
    if (onNorthOrSouth && !onWestOrEast) {
        if (region->meshX && region->meshCols >= 2) {
            const int col = MapRegion_AxisInterval(region->meshX, region->meshCols, x);
            const float x0 = region->meshX[col];
            const float x1 = region->meshX[col + 1];
            const float t = Clamp((x - x0) / fmaxf(x1 - x0, 1e-5f), 0.0f, 1.0f);
            return Lerp(heightFn(x0, z, ctx), heightFn(x1, z, ctx), t);
        }
        const float u = (x - region->minX) / region->stepX;
        const float x0 = region->minX + floorf(u) * region->stepX;
        const float x1 = x0 + region->stepX;
        const float t = Clamp((x - x0) / region->stepX, 0.0f, 1.0f);
        return Lerp(heightFn(x0, z, ctx), heightFn(x1, z, ctx), t);
    }
    return heightFn(x, z, ctx);
}

void MapProp_UnloadRegionPatchHighRes(MapRegionPatch *patch)
{
    if (!patch) return;
    if (patch->ready && patch->model.meshCount > 0) UnloadModel(patch->model);
    patch->model = (Model){0};
    patch->ready = false;
}

void MapProp_UnloadRegionPatch(MapRegionPatch *patch)
{
    if (!patch) return;
    MapProp_UnloadRegionPatchHighRes(patch);
    if (patch->proxyReady && patch->proxyModel.meshCount > 0) UnloadModel(patch->proxyModel);
    patch->proxyModel = (Model){0};
    patch->proxyReady = false;
}
