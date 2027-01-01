// Unified flooded-paddy layout (MapPaddyLayout) + rice planting generator.
// Included into map_props.c after map_props_surface.inl. One descriptor drives
// dike ridges, basin flattening, terrain-shader parcels, water rects and rice
// rows so the layers cannot drift apart (the pitch used to be restated in the
// world, the shader uniforms, the water loop and the planting loop).

static float MapPaddy_Hash01(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x & 0xFFFFu) / 65535.0f;
}

static float MapPaddy_Smooth(float edge0, float edge1, float value)
{
    const float span = edge1 - edge0;
    if (!(span > 1e-6f)) return (value >= edge0) ? 1.0f : 0.0f;
    const float t = Clamp((value - edge0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static int MapPaddy_ParcelCount(float span, float pitch)
{
    if (!(pitch > 0.1f) || !(span > 0.0f)) return 0;
    const float n = floorf(span / pitch + 0.001f);
    return n > 0.0f && (double)n < INT_MAX ? (int)n : 0;
}

int MapPaddyLayout_NsRidgeCount(const MapPaddyLayout *layout)
{
    if (!layout) return 0;
    return MapPaddy_ParcelCount(layout->maxX - layout->minX, layout->fieldWidth) + 1;
}

int MapPaddyLayout_EwRidgeCount(const MapPaddyLayout *layout)
{
    if (!layout) return 0;
    return MapPaddy_ParcelCount(layout->maxZ - layout->minZ, layout->fieldDepth) + 1;
}

int MapPaddyLayout_FillEwRidges(const MapPaddyLayout *layout, float *outZ, int maxOut)
{
    if (!layout || !outZ || maxOut <= 0) return 0;
    const int rows = MapPaddy_ParcelCount(layout->maxZ - layout->minZ, layout->fieldDepth);
    const int n = rows + 1 < maxOut ? rows + 1 : maxOut;
    for (int i = 0; i < n; ++i) outZ[i] = layout->minZ + layout->fieldDepth * (float)i;
    return n;
}

int MapPaddyLayout_FillNsRidges(const MapPaddyLayout *layout, float *outX, int maxOut)
{
    if (!layout || !outX || maxOut <= 0) return 0;
    const int cols = MapPaddy_ParcelCount(layout->maxX - layout->minX, layout->fieldWidth);
    const int n = cols + 1 < maxOut ? cols + 1 : maxOut;
    for (int i = 0; i < n; ++i) outX[i] = layout->minX + layout->fieldWidth * (float)i;
    return n;
}

void MapPaddyLayout_TerrainParams(const MapPaddyLayout *layout, Vector4 *rect, Vector4 *grid, Vector4 *gridNS)
{
    if (!layout) return;
    if (rect) *rect = (Vector4){layout->minX, layout->maxX, layout->minZ, layout->maxZ};
    if (grid) {
        const float freq = (layout->colSpacing > 0.01f) ? 6.2831853f / layout->colSpacing : 0.0f;
        *grid = (Vector4){layout->minX + layout->colSpacing * 0.5f, freq, layout->minZ, layout->fieldDepth};
    }
    if (gridNS) *gridNS = (Vector4){layout->minX, layout->fieldWidth, 0.0f, 0.0f};
}

bool MapPaddyLayout_FieldRect(const MapPaddyLayout *layout, int ewIndex, int nsIndex, float inset, Vector4 *outRect)
{
    if (!layout || !outRect) return false;
    const int rows = MapPaddy_ParcelCount(layout->maxZ - layout->minZ, layout->fieldDepth);
    const int cols = MapPaddy_ParcelCount(layout->maxX - layout->minX, layout->fieldWidth);
    if (ewIndex < 0 || ewIndex >= rows) return false;
    if (nsIndex >= cols) return false;
    const float x0 = (nsIndex < 0) ? layout->minX : layout->minX + layout->fieldWidth * (float)nsIndex;
    const float x1 = (nsIndex < 0) ? layout->maxX : x0 + layout->fieldWidth;
    const float z0 = layout->minZ + layout->fieldDepth * (float)ewIndex;
    const float z1 = z0 + layout->fieldDepth;
    if (x1 - x0 <= 2.0f * inset || z1 - z0 <= 2.0f * inset) return false;
    *outRect = (Vector4){x0 + inset, x1 - inset, z0 + inset, z1 - inset};
    return true;
}

float MapPaddyLayout_BasinMask(const MapPaddyLayout *layout, float x, float z, float feather)
{
    if (!layout) return 0.0f;
    const float f = feather > 0.0f ? feather : 0.0f;
    return MapPaddy_Smooth(layout->minX - f, layout->minX, x)
         * (1.0f - MapPaddy_Smooth(layout->maxX, layout->maxX + f, x))
         * MapPaddy_Smooth(layout->minZ - f, layout->minZ, z)
         * (1.0f - MapPaddy_Smooth(layout->maxZ, layout->maxZ + f, z));
}

void MapPaddyLayout_DikeConfig(const MapPaddyLayout *layout,
                               const float *ewRidgeZ, const float *nsRidgeX,
                               float (*groundHeight)(float, float, void *),
                               float (*roadClearance)(float, float, void *), void *ctx,
                               float texMeters, Texture2D diffuseTex,
                               MapPaddyDikeConfig *outCfg)
{
    if (!layout || !outCfg) return;
    memset(outCfg, 0, sizeof(*outCfg));
    const float ew = ceilf((layout->maxX - layout->minX + 0.4f) / 0.5f);
    const float ns = ceilf(layout->maxZ - layout->minZ + 0.4f);
    if (!(ew >= 1.0f && (double)ew < INT_MAX && ns >= 1.0f && (double)ns < INT_MAX))
        return;
    outCfg->ewRidgeZ = ewRidgeZ;
    outCfg->ewRidgeCount = MapPaddyLayout_EwRidgeCount(layout);
    outCfg->ewMinX = layout->minX - 0.20f;
    outCfg->ewStepX = 0.5f;
    outCfg->ewSlices = (int)ew + 1;
    outCfg->nsRidgeX = nsRidgeX;
    outCfg->nsRidgeCount = MapPaddyLayout_NsRidgeCount(layout);
    outCfg->nsMinZ = layout->minZ - 0.20f;
    outCfg->nsStepZ = 1.0f;
    outCfg->nsSlices = (int)ns + 1;
    outCfg->minFloorY = layout->floorY;
    outCfg->texMeters = texMeters;
    outCfg->diffuseTex = diffuseTex;
    outCfg->groundHeight = groundHeight;
    outCfg->roadClearance = roadClearance;
    outCfg->ctx = ctx;
    outCfg->seed = layout->seed;
    outCfg->crownJitter = 0.10f;
    outCfg->breachEvery = 17.0f;
}

// The approach barrier: rows bend around it. Clearance is 1-Lipschitz in z, so
// bisection between the parcel edge and an 8 m inward probe finds the first
// plantable z with the requested road margin.
static float MapPaddy_FitBoundary(float x, float edgeZ, float inward,
                                  float (*clearance)(float, float, void *), void *ctx)
{
    const float margin = 0.545f;
    float lo = edgeZ;
    if (!clearance || clearance(x, lo, ctx) >= margin) return lo;
    float hi = lo + inward;
    for (int i = 0; i < 10; ++i) {
        const float mid = 0.5f * (lo + hi);
        if (clearance(x, mid, ctx) < margin) lo = mid;
        else hi = mid;
    }
    return hi;
}

int MapPaddyLayout_GenerateRice(const MapPaddyLayout *layout,
                                MapMeadowPlacement *out, int capacity,
                                float (*sampleGroundY)(float, float, void *), void *groundCtx,
                                float (*clearance)(float, float, void *), void *clearanceCtx)
{
    if (!layout || !out || capacity <= 0) return 0;
    const int rows = MapPaddy_ParcelCount(layout->maxZ - layout->minZ, layout->fieldDepth);
    const int cols = MapPaddy_ParcelCount(layout->maxX - layout->minX, layout->fieldWidth);
    const float rowSpacing = layout->rowSpacing > 0.05f ? layout->rowSpacing : 0.73f;
    const float colSpacing = layout->colSpacing > 0.05f ? layout->colSpacing : 0.575f;
    const float marginX = 0.90f;
    const float marginZ = 1.25f;
    const float spanX = layout->fieldWidth - 2.0f * marginX;
    const float spanZ = layout->fieldDepth - 2.0f * marginZ;
    if (!rows || !cols || !(spanX > 0.2f && spanZ > 0.2f)) return 0;
    const float stepsX = roundf(spanX / colSpacing);
    const float stepsZ = roundf(spanZ / rowSpacing);
    if (!(stepsX >= 0 && (double)stepsX < INT_MAX &&
          stepsZ >= 0 && (double)stepsZ < INT_MAX)) return 0;
    const int nx = (int)stepsX + 1, nz = (int)stepsZ + 1;
    const unsigned int seed = layout->seed ? layout->seed : 1u;
    int count = 0;

    for (int ew = 0; ew < rows; ++ew) {
        const float parcelZ0 = layout->minZ + layout->fieldDepth * (float)ew;
        for (int ns = 0; ns < cols; ++ns) {
            const float parcelX0 = layout->minX + layout->fieldWidth * (float)ns;
            const float maturity = MapPaddy_Hash01(seed + (unsigned int)ew * 131u + (unsigned int)ns * 17u + 7201u);
            const float x0 = parcelX0 + marginX;
            const float zEdge0 = parcelZ0 + marginZ;
            const float zEdge1 = parcelZ0 + layout->fieldDepth - marginZ;

            for (int c = 0; c < nx; ++c) {
                const float cx = x0 + spanX * ((float)c / (float)(nx > 1 ? nx - 1 : 1));
                const float first = MapPaddy_FitBoundary(cx, zEdge0, 8.0f, clearance, clearanceCtx);
                const float last = MapPaddy_FitBoundary(cx, zEdge1, -8.0f, clearance, clearanceCtx);
                if (last <= first) continue;
                const float bend = 0.06f * (1.0f + sinf(0.34f * cx + (float)ew + (float)ns * 1.7f));
                for (int r = 0; r < nz; ++r) {
                    if (count >= capacity) return count;
                    const unsigned int h = seed + (unsigned int)ew * 76931u + (unsigned int)ns * 4099u +
                                           (unsigned int)r * 131u + (unsigned int)c * 7u + 85104u;
                    const float rotation = MapPaddy_Hash01(h);
                    if (rotation < 0.04f) continue;
                    const float x = cx + 0.12f * MapPaddy_Hash01(h + 315u);
                    const float row = Lerp(first, last, (float)r / (float)(nz > 1 ? nz - 1 : 1));
                    const float z = row + 0.12f * MapPaddy_Hash01(h + 189u) + bend;
                    if (clearance && clearance(x, z, clearanceCtx) < 0.545f) continue;
                    const float gy = sampleGroundY ? sampleGroundY(x, z, groundCtx) : layout->floorY;
                    if (gy != gy || gy < -1e4f || gy > 1e4f) continue; // NAN miss
                    const float growth = 0.40f * maturity + 0.60f * MapPaddy_Hash01(h + 175u);
                    out[count++] = (MapMeadowPlacement){
                        .position = {x, gy, z},
                        .radius = 0.28f,
                        .height = 0.80f + 0.24f * growth,
                        .rotationDeg = 360.0f * rotation,
                        .phase = MapPaddy_Hash01(h + 137u)};
                }
            }
        }
    }
    return count;
}
