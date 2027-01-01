// Ground plane — splatmap blend of grass/path textures (maps/toolkit/shaders/ground_splat.fs).
// #include'd once from map_props.c — not a standalone translation unit.
#include <limits.h>
#include <float.h>
#include <stdint.h>

// Biến toàn cục (static) để lưu trữ Shader và vị trí các biến (Uniform Locations)
// Giúp tối ưu hiệu năng, tránh việc phải tìm location mỗi frame.
static int locIslandRect = -1, locIslandShape = -1;
static Shader groundShader = {0};
static unsigned int s_groundShaderId = 0;
static int locLightDir = -1;
static int locLightColor = -1;
static int locAmbientColor = -1;
static int locViewPos = -1;
static int locTime = -1;
static int locPathSegs = -1;
static int locPathSegCount = -1;
static int locLakeParams = -1;
static int locGroundOffset = -1;
static int locGroundTiling = -1, locGroundCloudNoise = -1;
static int locGroundDetail = -1;
static int locGroundReliefSampler = -1, locGroundReliefEnabled = -1;
static int locGroundDebrisSampler = -1, locGroundDebrisEnabled = -1;
static int locGroundRockSampler = -1, locGroundRockNormalSampler = -1, locGroundRockEnabled = -1;
static int locEcologyRect = -1;
static int locEcologyEnabled = -1;
static int locEcologySampler = -1, locEcologyDistanceSampler = -1;
static int locGroundCloudUV = -1, locGroundCloudShape = -1, locGroundCloudProjection = -1;
static int locThinShadowBoost = -1;
static int locGroundWetness = -1;
static int locTexGrass = -1, locTexPath = -1;
static int locTexGrassMaterial = -1, locTexSoilMaterial = -1;
static int locSeismicOriginDir = -1, locSeismicParams = -1, locSeismicProfile = -1;
static int locAridBiomeFactor = -1, locStrataStrength = -1;
static int locAridGrusColor = -1, locAridHardpanColor = -1, locAridLichenColor = -1;
static int locVolcanicBiomeFactor = -1, locMagmaGlowStrength = -1;
static int locVolcanicAshColor = -1, locVolcanicScoriaColor = -1, locVolcanicSulfurColor = -1;
static int locAlpineBiomeFactor = -1, locSnowSparkleStrength = -1;
static int locAlpineSnowColor = -1, locAlpinePermafrostColor = -1, locAlpineGlacialIceColor = -1;
static int locMetallicBiomeFactor = -1, locOreVeinStrength = -1;
static int locGoldVeinColor = -1, locSilverVeinColor = -1, locIronSlateColor = -1;

static MapGroundBiomeProfile s_groundBiomeProfile = {
    .aridFactor = 0.0f,
    .strataStrength = 0.25f,
    .grusColor = {0.58f, 0.46f, 0.34f},
    .hardpanColor = {0.42f, 0.31f, 0.21f},
    .lichenColor = {0.50f, 0.40f, 0.19f},
    .volcanicFactor = 0.0f,
    .magmaGlowStrength = 0.0f,
    .ashColor = {0.16f, 0.15f, 0.16f},
    .scoriaColor = {0.34f, 0.14f, 0.10f},
    .sulfurColor = {0.62f, 0.50f, 0.16f},
    .alpineFactor = 0.0f,
    .snowSparkleStrength = 0.0f,
    .snowColor = {0.88f, 0.92f, 0.97f},
    .permafrostColor = {0.22f, 0.26f, 0.32f},
    .glacialIceColor = {0.36f, 0.72f, 0.86f},
    .metallicFactor = 0.0f,
    .oreVeinStrength = 0.0f,
    .goldVeinColor = {1.00f, 0.78f, 0.24f},
    .silverVeinColor = {0.92f, 0.95f, 0.99f},
    .ironSlateColor = {0.22f, 0.24f, 0.28f}};
static bool s_groundBiomeDirty = true;

#define MAX_GROUND_PATH_SEGS 16
#define GROUND_CLOUD_TEXTURE_SLOT 7         // Raw 2D binding; not a cubemap material map.
#define GROUND_RELIEF_TEXTURE_SLOT 8        // Separate 2D resource, never material normals/roughness.
#define GROUND_DEBRIS_TEXTURE_SLOT 9        // Macro debris distribution map (R=litter, G=scree, B=twigs, A=moss).
#define GROUND_ECOLOGY_TEXTURE_SLOT 10      // Macro habitat / vegetation suitability.
#define GROUND_ECOLOGY_DIST_TEXTURE_SLOT 11 // Metric path & shore signed distance.
#define GROUND_ROCK_TEXTURE_SLOT 12         // Dedicated high-resolution cliff/crag rock diffuse.
#define GROUND_ROCK_NORMAL_SLOT 13          // Packed normal RGB + roughness for triplanar cliffs.
static Vector4 s_groundPathSegs[MAX_GROUND_PATH_SEGS];
static int s_groundPathSegCount = 0;
static Vector4 s_groundLakeParams = {0};
static bool s_groundHabitatDirty = true;

// Cache trạng thái đã upload lên groundShader để loại bỏ các lần gọi SetShaderValue / SetShaderValueV dư thừa
static unsigned int s_groundStateShaderId = 0;
static Vector4 s_groundCachedIslandRect = {0};
static Vector4 s_groundCachedIslandShape = {0};
static Vector2 s_groundCachedTiling = {0};
static Vector4 s_groundCachedEcologyRect = {0};
static int s_groundCachedReliefEnabled = -1;
static int s_groundCachedDebrisEnabled = -1;
static int s_groundCachedRockEnabled = -1;
static int s_groundCachedEcologyEnabled = -1;
static float s_groundCachedWetness = -1.0f;
static Vector3 s_groundCachedOffset = {0};
static Vector3 s_groundCachedLightDir = {0};
static Vector4 s_groundCachedLightCol = {0};
static Vector4 s_groundCachedAmbCol = {0};
static Vector3 s_groundCachedViewPos = {0};
static Vector4 s_groundCachedCloudUV = {0};
static Vector4 s_groundCachedCloudShape = {0};
static Vector2 s_groundCachedCloudProj = {0};
static Vector4 s_groundCachedSeismicOrigin = {0};
static Vector4 s_groundCachedSeismicParams = {0};
static Vector4 s_groundCachedSeismicProfile = {0};

#define GROUND_UPLOAD_SAMPLER_SLOTS(shader)                                              \
    do                                                                                   \
    {                                                                                    \
        const struct {                                                                   \
            int loc;                                                                     \
            int slot;                                                                    \
        } groundSamplerBindings_[] = {                                                   \
            {locTexGrass, 1},                                                            \
            {locTexPath, 2},                                                             \
            {locTexGrassMaterial, MATERIAL_MAP_ROUGHNESS},                               \
            {locTexSoilMaterial, MATERIAL_MAP_EMISSION},                                 \
            {locGroundCloudNoise, GROUND_CLOUD_TEXTURE_SLOT},                            \
            {locGroundReliefSampler, GROUND_RELIEF_TEXTURE_SLOT},                        \
            {locGroundDebrisSampler, GROUND_DEBRIS_TEXTURE_SLOT},                        \
            {locEcologySampler, GROUND_ECOLOGY_TEXTURE_SLOT},                            \
            {locEcologyDistanceSampler, GROUND_ECOLOGY_DIST_TEXTURE_SLOT},               \
            {locGroundRockSampler, GROUND_ROCK_TEXTURE_SLOT},                            \
            {locGroundRockNormalSampler, GROUND_ROCK_NORMAL_SLOT},                       \
        };                                                                               \
        for (int groundSlotIdx_ = 0;                                                     \
             groundSlotIdx_ < (int)(sizeof(groundSamplerBindings_) /                     \
                                    sizeof(groundSamplerBindings_[0]));                  \
             groundSlotIdx_++)                                                           \
        {                                                                                \
            if (groundSamplerBindings_[groundSlotIdx_].loc >= 0)                         \
            {                                                                            \
                SetShaderValue((shader), groundSamplerBindings_[groundSlotIdx_].loc,     \
                               &groundSamplerBindings_[groundSlotIdx_].slot,             \
                               SHADER_UNIFORM_INT);                                      \
            }                                                                            \
        }                                                                                \
    } while (0)

static inline bool Ground_Vec2Eq(Vector2 a, Vector2 b)
{
    return a.x == b.x && a.y == b.y;
}

static inline bool Ground_Vec3Eq(Vector3 a, Vector3 b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

static inline bool Ground_Vec4Eq(Vector4 a, Vector4 b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

static inline int Ground_GetTerrainFilterMode(void)
{
    GfxQuality q = GfxQuality_Get();
    if (q >= GFX_HIGH)
        return TEXTURE_FILTER_ANISOTROPIC_8X;
    if (q == GFX_MED)
        return TEXTURE_FILTER_ANISOTROPIC_4X;
    return TEXTURE_FILTER_TRILINEAR;
}

// Shadow-caster sphere test: culls against Left/Right/Bottom/Top/Far planes (0,1,2,3,5)
// while intentionally skipping Near (4) so tall ridges between the sun and shadow box still cast shadows.
static inline bool Ground_ShadowFrustumCullsSphere(const MapPropViewFrustum *f, Vector3 c, float radius)
{
    const float negR = -radius;
    if (f->p[0][0] * c.x + f->p[0][1] * c.y + f->p[0][2] * c.z + f->p[0][3] < negR)
        return true;
    if (f->p[1][0] * c.x + f->p[1][1] * c.y + f->p[1][2] * c.z + f->p[1][3] < negR)
        return true;
    if (f->p[2][0] * c.x + f->p[2][1] * c.y + f->p[2][2] * c.z + f->p[2][3] < negR)
        return true;
    if (f->p[3][0] * c.x + f->p[3][1] * c.y + f->p[3][2] * c.z + f->p[3][3] < negR)
        return true;
    if (f->p[5][0] * c.x + f->p[5][1] * c.y + f->p[5][2] * c.z + f->p[5][3] < negR)
        return true;
    return false;
}

// ── MapGroundLookup — an XZ bin grid over the ground mesh's triangles ────────

static void GroundLookup_Free(MapGroundLookup *g)
{
    if (!g)
        return;
    if (g->cellStart)
    {
        RL_FREE(g->cellStart);
        g->cellStart = NULL;
    }
    if (g->cellItems)
    {
        RL_FREE(g->cellItems);
        g->cellItems = NULL;
    }
    if (g->hfHeights)
    {
        RL_FREE(g->hfHeights);
        g->hfHeights = NULL;
    }
    g->hfW = 0;
    g->hfH = 0;
    g->built = false;
}

static inline void GroundLookup_Tri(const MapGroundLookup *g, int t,
                                    Vector3 *a, Vector3 *b, Vector3 *c)
{
    int i0, i1, i2;
    if (g->indices)
    {
        i0 = g->indices[t * 3 + 0];
        i1 = g->indices[t * 3 + 1];
        i2 = g->indices[t * 3 + 2];
    }
    else
    {
        i0 = t * 3 + 0;
        i1 = t * 3 + 1;
        i2 = t * 3 + 2;
    }
    const float *restrict v = g->verts;
    *a = (Vector3){v[i0 * 3], v[i0 * 3 + 1], v[i0 * 3 + 2]};
    *b = (Vector3){v[i1 * 3], v[i1 * 3 + 1], v[i1 * 3 + 2]};
    *c = (Vector3){v[i2 * 3], v[i2 * 3 + 1], v[i2 * 3 + 2]};
}

static bool GroundLookup_Build(MapGroundLookup *g, const Mesh *mesh)
{
    GroundLookup_Free(g);
    if (g == NULL || mesh == NULL || mesh->vertices == NULL || mesh->triangleCount < 1 ||
        mesh->triangleCount > INT_MAX / 3 || mesh->vertexCount < 1 ||
        mesh->vertexCount > INT_MAX / 3 ||
        (!mesh->indices && mesh->triangleCount > mesh->vertexCount / 3))
        return false;

    g->verts = mesh->vertices;
    g->indices = mesh->indices;
    g->normals = mesh->normals;
    g->triCount = mesh->triangleCount;

    const float *restrict verts = g->verts;
    const unsigned short *restrict indices = g->indices;
    const int triCount = g->triCount;
    if (indices)
        for (int i = 0; i < triCount * 3; ++i)
            if (indices[i] >= mesh->vertexCount) return false;

    float minX = FLT_MAX, maxX = -FLT_MAX, minZ = FLT_MAX, maxZ = -FLT_MAX;
    bool haveValid = false;
    for (int t = 0; t < triCount; t++)
    {
        const int i0 = indices ? indices[t * 3 + 0] : (t * 3 + 0);
        const int i1 = indices ? indices[t * 3 + 1] : (t * 3 + 1);
        const int i2 = indices ? indices[t * 3 + 2] : (t * 3 + 2);
        const float ax = verts[i0 * 3 + 0], az = verts[i0 * 3 + 2];
        const float bx = verts[i1 * 3 + 0], bz = verts[i1 * 3 + 2];
        const float cx = verts[i2 * 3 + 0], cz = verts[i2 * 3 + 2];
        if (!isfinite(ax) || !isfinite(az) || !isfinite(bx) || !isfinite(bz) ||
            !isfinite(cx) || !isfinite(cz))
            continue;
        haveValid = true;
        const float loX = fminf(ax, fminf(bx, cx)), hiX = fmaxf(ax, fmaxf(bx, cx));
        const float loZ = fminf(az, fminf(bz, cz)), hiZ = fmaxf(az, fmaxf(bz, cz));
        if (loX < minX)
            minX = loX;
        if (hiX > maxX)
            maxX = hiX;
        if (loZ < minZ)
            minZ = loZ;
        if (hiZ > maxZ)
            maxZ = hiZ;
    }
    if (!haveValid)
        return false;

    float spanX = maxX - minX, spanZ = maxZ - minZ;
    if (!(spanX > 1e-4f) || !(spanZ > 1e-4f))
        return false;

    // Pad upper span slightly so points lying exactly on maxX / maxZ map into cell (n - 1)
    spanX *= 1.00001f;
    spanZ *= 1.00001f;
    if (!isfinite(spanX) || !isfinite(spanZ)) return false;

    int n = (int)sqrtf((float)triCount * 0.5f);
    if (n < 4)
        n = 4;
    if (n > 512)
        n = 512;
    g->nx = n;
    g->nz = n;
    g->minX = minX;
    g->minZ = minZ;
    g->invCellX = (float)g->nx / spanX;
    g->invCellZ = (float)g->nz / spanZ;

    const int cells = g->nx * g->nz;
    g->cellStart = (int *)RL_CALLOC((size_t)cells + 1u, sizeof(int));
    if (g->cellStart == NULL)
        return false;

    const float invCellX = g->invCellX;
    const float invCellZ = g->invCellZ;
    const int maxCellX = g->nx - 1;
    const int maxCellZ = g->nz - 1;

    unsigned int totalRefs = 0;
    for (int pass = 0; pass < 2; pass++)
    {
        for (int t = 0; t < triCount; t++)
        {
            const int i0 = indices ? indices[t * 3 + 0] : (t * 3 + 0);
            const int i1 = indices ? indices[t * 3 + 1] : (t * 3 + 1);
            const int i2 = indices ? indices[t * 3 + 2] : (t * 3 + 2);
            const float ax = verts[i0 * 3 + 0], az = verts[i0 * 3 + 2];
            const float bx = verts[i1 * 3 + 0], bz = verts[i1 * 3 + 2];
            const float cx = verts[i2 * 3 + 0], cz = verts[i2 * 3 + 2];
            if (!isfinite(ax) || !isfinite(az) || !isfinite(bx) || !isfinite(bz) ||
                !isfinite(cx) || !isfinite(cz))
                continue;

            int x0 = (int)((fminf(ax, fminf(bx, cx)) - minX) * invCellX);
            int x1 = (int)((fmaxf(ax, fmaxf(bx, cx)) - minX) * invCellX);
            int z0 = (int)((fminf(az, fminf(bz, cz)) - minZ) * invCellZ);
            int z1 = (int)((fmaxf(az, fmaxf(bz, cz)) - minZ) * invCellZ);
            if (x0 < 0)
                x0 = 0;
            if (x1 > maxCellX)
                x1 = maxCellX;
            if (z0 < 0)
                z0 = 0;
            if (z1 > maxCellZ)
                z1 = maxCellZ;
            if (pass == 0)
            {
                unsigned int add = (unsigned int)((x1-x0+1)*(z1-z0+1));
                if (add > (unsigned int)(INT_MAX / (int)sizeof(int)) - totalRefs)
                { GroundLookup_Free(g); return false; }
                totalRefs += add;
            }
            for (int z = z0; z <= z1; z++)
            {
                const int rowOffset = z * n;
                for (int x = x0; x <= x1; x++)
                {
                    const int cell = rowOffset + x;
                    if (pass == 0)
                        g->cellStart[cell + 1]++;
                    else
                        g->cellItems[g->cellStart[cell]++] = t;
                }
            }
        }
        if (pass == 0)
        {
            for (int i = 0; i < cells; i++)
                g->cellStart[i + 1] += g->cellStart[i];
            if (g->cellStart[cells] <= 0)
            {
                GroundLookup_Free(g);
                return false;
            }
            g->cellItems = (int *)RL_MALLOC((size_t)g->cellStart[cells] * sizeof(int));
            if (g->cellItems == NULL)
            {
                GroundLookup_Free(g);
                return false;
            }
        }
    }
    for (int i = cells; i > 0; i--)
        g->cellStart[i] = g->cellStart[i - 1];
    g->cellStart[0] = 0;

    g->built = true;
    return true;
}

// Local-space (x, z) -> local Y and surface normal.
// Rejects non-containing triangles via unnormalized barycentric signs before dividing,
// eliminating ~85% of hardware divisions per ground sample.
static bool GroundLookup_Sample(const MapGroundLookup *g, float lx, float lz,
                                float *outY, Vector3 *outNormal)
{
    if (!g || !g->built || !isfinite(lx) || !isfinite(lz))
        return false;

    if (g->hfHeights && g->hfW >= 2 && g->hfH >= 2)
    {
        if (!(lx >= 0.0f && lz >= 0.0f && lx <= g->hfWidth && lz <= g->hfDepth) ||
            !(g->hfWidth > 1e-6f && g->hfDepth > 1e-6f))
            return false;

        const float wm1 = (float)(g->hfW - 1);
        const float hm1 = (float)(g->hfH - 1);
        const float invW = 1.0f / g->hfWidth;
        const float invD = 1.0f / g->hfDepth;
        const float u = lx * invW * wm1;
        const float v = lz * invD * hm1;
        int ix = u >= wm1 ? g->hfW - 2 : (int)u;
        int iz = v >= hm1 ? g->hfH - 2 : (int)v;
        if (ix >= g->hfW - 1)
            ix = g->hfW - 2;
        if (iz >= g->hfH - 1)
            iz = g->hfH - 2;
        if (ix < 0)
            ix = 0;
        if (iz < 0)
            iz = 0;
        const float tx = u - (float)ix;
        const float tz = v - (float)iz;
        const float scaleY = g->hfTotalHeight * (1.0f / 65535.0f);
        const int w = g->hfW;
        const size_t row0 = (size_t)iz * (size_t)w + (size_t)ix;
        const size_t row1 = row0 + (size_t)w;
        const float h00 = (float)g->hfHeights[row0] * scaleY;
        const float h11 = (float)g->hfHeights[row1 + 1] * scaleY;
        // Height-only queries need only the three corners of the chosen triangle.
        const bool upper = tx >= tz;
        const float h10 = (upper || outNormal) ? (float)g->hfHeights[row0 + 1] * scaleY : 0.0f;
        const float h01 = (!upper || outNormal) ? (float)g->hfHeights[row1] * scaleY : 0.0f;

        // Matches the rendered quad triangulation in Ground_CreateHeightfieldTiledFromImage:
        // diagonal runs (0,0)->(1,1): tri (a,d,c) for tx >= tz, tri (a,b,d) for tx < tz.
        const float y = upper
                            ? (h00 + tx * (h10 - h00) + tz * (h11 - h10))
                            : (h00 + tx * (h11 - h01) + tz * (h01 - h00));
        if (outY)
            *outY = y;
        if (outNormal)
        {
            const float invDx = wm1 * invW;
            const float invDz = hm1 * invD;
            const float dYdX = ((h10 - h00) * (1.0f - tz) + (h11 - h01) * tz) * invDx;
            const float dYdZ = ((h01 - h00) * (1.0f - tx) + (h11 - h10) * tx) * invDz;
            const float invLen = 1.0f / sqrtf(dYdX * dYdX + 1.0f + dYdZ * dYdZ);
            *outNormal = (Vector3){-dYdX * invLen, invLen, -dYdZ * invLen};
        }
        return true;
    }

    const float relX = lx - g->minX;
    const float relZ = lz - g->minZ;
    if (!(relX >= 0.0f && relZ >= 0.0f))
        return false;

    const float fx = relX * g->invCellX;
    const float fz = relZ * g->invCellZ;
    if (!(fx < (float)g->nx && fz < (float)g->nz))
        return false;
    const int cx = (int)fx;
    const int cz = (int)fz;
    if (cx < 0 || cx >= g->nx || cz < 0 || cz >= g->nz)
        return false;

    const int cell = cz * g->nx + cx;
    const int *restrict from = &g->cellItems[g->cellStart[cell]];
    const int *restrict to = &g->cellItems[g->cellStart[cell + 1]];

    int bestTri = -1;
    float bestY = -FLT_MAX;
    float bestW0 = 0.0f, bestW1 = 0.0f, bestW2 = 0.0f;
    int bestI0 = 0, bestI1 = 0, bestI2 = 0;
    const float *restrict verts = g->verts;
    const unsigned short *restrict indices = g->indices;
    const float eps = 1e-5f;

    for (const int *it = from; it != to; it++)
    {
        const int t = *it;
        int i0, i1, i2;
        if (indices)
        {
            i0 = indices[t * 3 + 0];
            i1 = indices[t * 3 + 1];
            i2 = indices[t * 3 + 2];
        }
        else
        {
            i0 = t * 3 + 0;
            i1 = t * 3 + 1;
            i2 = t * 3 + 2;
        }

        const float ax = verts[i0 * 3 + 0], az = verts[i0 * 3 + 2];
        const float bx = verts[i1 * 3 + 0], bz = verts[i1 * 3 + 2];
        const float cx_v = verts[i2 * 3 + 0], cz_v = verts[i2 * 3 + 2];

        const float d = (bz - cz_v) * (ax - cx_v) + (cx_v - bx) * (az - cz_v);
        if (fabsf(d) < 1e-12f)
            continue;

        const float dx = lx - cx_v;
        const float dz = lz - cz_v;
        const float num0 = (bz - cz_v) * dx + (cx_v - bx) * dz;
        const float num1 = (cz_v - az) * dx + (ax - cx_v) * dz;
        const float num2 = d - num0 - num1;

        if (d > 0.0f)
        {
            const float negEpsD = -eps * d;
            if (num0 < negEpsD || num1 < negEpsD || num2 < negEpsD)
                continue;
        }
        else
        {
            const float posEpsD = -eps * d; // positive since d < 0
            if (num0 > posEpsD || num1 > posEpsD || num2 > posEpsD)
                continue;
        }

        const float invD = 1.0f / d;
        const float w0 = num0 * invD;
        const float w1 = num1 * invD;
        const float w2 = 1.0f - w0 - w1;

        const float y = w0 * verts[i0 * 3 + 1] + w1 * verts[i1 * 3 + 1] + w2 * verts[i2 * 3 + 1];
        if (bestTri < 0 || y > bestY)
        {
            bestY = y;
            bestTri = t;
            bestW0 = w0;
            bestW1 = w1;
            bestW2 = w2;
            bestI0 = i0;
            bestI1 = i1;
            bestI2 = i2;
        }
    }
    if (bestTri < 0)
        return false;
    if (outY)
        *outY = bestY;
    if (outNormal)
    {
        if (g->normals)
        {
            const float *restrict norms = g->normals;
            const Vector3 n = {
                bestW0 * norms[bestI0 * 3 + 0] + bestW1 * norms[bestI1 * 3 + 0] + bestW2 * norms[bestI2 * 3 + 0],
                bestW0 * norms[bestI0 * 3 + 1] + bestW1 * norms[bestI1 * 3 + 1] + bestW2 * norms[bestI2 * 3 + 1],
                bestW0 * norms[bestI0 * 3 + 2] + bestW1 * norms[bestI1 * 3 + 2] + bestW2 * norms[bestI2 * 3 + 2]};
            const float lenSq = n.x * n.x + n.y * n.y + n.z * n.z;
            if (lenSq > 1e-6f)
            {
                const float invLen = 1.0f / sqrtf(lenSq);
                *outNormal = (Vector3){n.x * invLen, n.y * invLen, n.z * invLen};
            }
            else
            {
                *outNormal = (Vector3){0.0f, 1.0f, 0.0f};
            }
        }
        else
        {
            Vector3 a, b, c;
            GroundLookup_Tri(g, bestTri, &a, &b, &c);
            Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
            if (n.y < 0.0f)
                n = Vector3Negate(n);
            const float lenSq = n.x * n.x + n.y * n.y + n.z * n.z;
            if (lenSq > 1e-12f)
            {
                const float invLen = 1.0f / sqrtf(lenSq);
                *outNormal = (Vector3){n.x * invLen, n.y * invLen, n.z * invLen};
            }
            else
            {
                *outNormal = (Vector3){0.0f, 1.0f, 0.0f};
            }
        }
    }
    return true;
}

static void GroundLookup_Verify(const MapGroundSurface *ground)
{
    const char *v = getenv("WUXING_GROUND_LOOKUP_VERIFY");
    if (v == NULL || *v == '\0' || *v == '0')
        return;
    if (!ground->lookup.built || ground->model.meshCount < 1 || ground->lookup.hfHeights != NULL)
    {
        TraceLog(LOG_WARNING, "GROUND LOOKUP VERIFY: no triangle grid to verify");
        return;
    }
    const MapGroundLookup *g = &ground->lookup;
    Mesh mesh = ground->model.meshes[0];
    float spanX = (float)g->nx / g->invCellX, spanZ = (float)g->nz / g->invCellZ;

    const int N = 64;
    int probes = 0, agree = 0, missBoth = 0, disagreeHit = 0;
    double maxDelta = 0.0, tFast = 0.0, tRay = 0.0;
    for (int j = 0; j < N; j++)
    {
        for (int i = 0; i < N; i++)
        {
            float lx = g->minX + spanX * ((float)i + 0.5f) / (float)N;
            float lz = g->minZ + spanZ * ((float)j + 0.5f) / (float)N;
            probes++;

            double t0 = GetTime();
            float fy;
            Vector3 fn;
            bool fHit = GroundLookup_Sample(g, lx, lz, &fy, &fn);
            tFast += GetTime() - t0;

            t0 = GetTime();
            Ray ray = {(Vector3){lx, 1000.0f, lz}, (Vector3){0.0f, -1.0f, 0.0f}};
            RayCollision rc = GetRayCollisionMesh(ray, mesh, MatrixIdentity());
            tRay += GetTime() - t0;

            if (!fHit && !rc.hit)
            {
                missBoth++;
                agree++;
                continue;
            }
            if (fHit != rc.hit)
            {
                disagreeHit++;
                continue;
            }
            double d = fabs((double)fy - (double)rc.point.y);
            if (d > maxDelta)
                maxDelta = d;
            if (d < 1e-3)
                agree++;
        }
    }
    TraceLog(LOG_INFO, "GROUND LOOKUP VERIFY: %d probes, %d agree, %d hit-mismatch, "
                       "%d missed by both, max |dY| = %.6f m",
             probes, agree, disagreeHit, missBoth, maxDelta);
    TraceLog(LOG_INFO, "GROUND LOOKUP VERIFY: grid %.3f us/sample, raycast %.3f us/sample "
                       "(%d triangles, %dx%d bins)",
             tFast * 1e6 / probes, tRay * 1e6 / probes, g->triCount, g->nx, g->nz);
}

typedef struct
{
    int key;
    Shader shader;
} GroundShaderVariantEntry;

enum { GROUND_SHADER_CACHE_CAP = 32 };
static GroundShaderVariantEntry s_groundVariantCache[GROUND_SHADER_CACHE_CAP] = {0};
static int s_groundVariantCacheCount = 0;
static int s_groundLoadedMask = -1;
static int s_groundLoadedShadow = -1;

static inline int Ground_GetActiveShadowQuality(void)
{
    const int quality = (int)GfxQuality_Get();
    if (quality >= (int)GFX_ULTRA)
        return 3;
    if (quality >= (int)GFX_HIGH)
        return 2;
    if (quality >= (int)GFX_MED)
        return 1;
    return 0;
}

enum { GROUND_BIOME_FULL_SHIFT = 4 };

static inline int Ground_BiomeVariantBits(float factor, int bit)
{
    if (factor == 1.0f)
        return bit | (bit << GROUND_BIOME_FULL_SHIFT);
    return factor > 0.005f ? bit : 0;
}

static inline int Ground_GetActiveBiomeMask(void)
{
    return Ground_BiomeVariantBits(s_groundBiomeProfile.aridFactor, 1) |
           Ground_BiomeVariantBits(s_groundBiomeProfile.volcanicFactor, 2) |
           Ground_BiomeVariantBits(s_groundBiomeProfile.alpineFactor, 4) |
           Ground_BiomeVariantBits(s_groundBiomeProfile.metallicFactor, 8);
}

static Shader Ground_GetOrLoadVariant(int biomeMask, int shadowQuality)
{
    const int masked = biomeMask & 15;
    const int full = (biomeMask >> GROUND_BIOME_FULL_SHIFT) & masked;
    const int sq = shadowQuality & 3;
    const int key = ((masked | (full << GROUND_BIOME_FULL_SHIFT)) << 2) | sq;
    for (int i = 0; i < s_groundVariantCacheCount; i++)
    {
        if (s_groundVariantCache[i].key == key && s_groundVariantCache[i].shader.id != 0)
            return s_groundVariantCache[i].shader;
    }
    char defines[160];
    snprintf(defines, sizeof(defines),
             "#define GROUND_BIOME_MASK %d\n#define GROUND_BIOME_FULL_MASK %d\n"
             "#define MAP_SHADOW_FILTER_QUALITY %d\n",
             masked, full, sq);
#ifdef __ANDROID__
    Shader sh = ResourceManager_LoadShaderVariant("maps/toolkit/shaders/ground_splat.vs",
                                                  "maps/toolkit/shaders/ground_splat_mobile.fs",
                                                  defines);
#else
    Shader sh = ResourceManager_LoadShaderVariant("maps/toolkit/shaders/ground_splat.vs",
                                                  "maps/toolkit/shaders/ground_splat.fs",
                                                  defines);
#endif
    if (full && (!sh.id || sh.id == rlGetShaderIdDefault()))
        sh = Ground_GetOrLoadVariant(masked, sq);
    if (sh.id != 0 && s_groundVariantCacheCount < GROUND_SHADER_CACHE_CAP)
    {
        s_groundVariantCache[s_groundVariantCacheCount++] = (GroundShaderVariantEntry){
            .key = key, .shader = sh};
    }
    return sh;
}

static void Ground_BindActiveShader(Shader shader)
{
    groundShader = shader;
    if (shader.id == 0 || s_groundShaderId == shader.id)
        return;

    shader.locs[SHADER_LOC_MATRIX_MODEL] =
        GetShaderLocation(shader, "matModel");
    shader.locs[SHADER_LOC_VERTEX_NORMAL] =
        GetShaderLocationAttrib(shader, "vertexNormal");
    shader.locs[SHADER_LOC_MAP_ROUGHNESS] =
        GetShaderLocation(shader, "texGrassMaterial");
    shader.locs[SHADER_LOC_MAP_EMISSION] =
        GetShaderLocation(shader, "texSoilMaterial");
    shader.locs[SHADER_LOC_MAP_SPECULAR] = GetShaderLocation(shader, "texGrass");
    shader.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(shader, "texPath");
    MapShadow_ConfigureShader(shader);

    locIslandRect = GetShaderLocation(shader, "u_islandRect");
    locIslandShape = GetShaderLocation(shader, "u_islandShape");
    locLightDir = GetShaderLocation(shader, "lightDir");
    locLightColor = GetShaderLocation(shader, "lightColor");
    locAmbientColor = GetShaderLocation(shader, "ambientColor");
    locViewPos = GetShaderLocation(shader, "viewPos");
    locTime = GetShaderLocation(shader, "u_time");
    locPathSegs = GetShaderLocation(shader, "u_pathSegs");
    locPathSegCount = GetShaderLocation(shader, "u_pathSegCount");
    locLakeParams = GetShaderLocation(shader, "u_lakeParams");
    locGroundOffset = GetShaderLocation(shader, "u_groundOffset");
    locGroundTiling = GetShaderLocation(shader, "tiling");
    locGroundCloudNoise = GetShaderLocation(shader, "u_cloudNoise");
    locGroundDetail = GetShaderLocation(shader, "u_groundDetail");
    locGroundReliefSampler = GetShaderLocation(shader, "u_groundRelief");
    locGroundReliefEnabled = GetShaderLocation(shader, "u_groundReliefEnabled");
    locGroundDebrisSampler = GetShaderLocation(shader, "u_groundDebris");
    locGroundDebrisEnabled = GetShaderLocation(shader, "u_groundDebrisEnabled");
    locGroundRockSampler = GetShaderLocation(shader, "u_groundRock");
    locGroundRockNormalSampler = GetShaderLocation(shader, "u_groundRockNormal");
    locGroundRockEnabled = GetShaderLocation(shader, "u_groundRockEnabled");
    locEcologyRect = GetShaderLocation(shader, "u_ecologyRect");
    locEcologyEnabled = GetShaderLocation(shader, "u_ecologyEnabled");
    locGroundCloudUV = GetShaderLocation(shader, "u_cloudUV");
    locGroundCloudShape = GetShaderLocation(shader, "u_cloudShape");
    locGroundCloudProjection = GetShaderLocation(shader, "u_cloudProjection");
    locEcologySampler = GetShaderLocation(shader, "u_ecology");
    locEcologyDistanceSampler = GetShaderLocation(shader, "u_ecologyDistance");
    locThinShadowBoost = GetShaderLocation(shader, "u_shadowThinFeatureBoost");
    locGroundWetness = GetShaderLocation(shader, "u_groundWetness");
    locTexGrass = GetShaderLocation(shader, "texGrass");
    locTexPath = GetShaderLocation(shader, "texPath");
    locTexGrassMaterial = GetShaderLocation(shader, "texGrassMaterial");
    locTexSoilMaterial = GetShaderLocation(shader, "texSoilMaterial");
    locSeismicOriginDir = GetShaderLocation(shader, "u_seismicOriginDir");
    locSeismicParams = GetShaderLocation(shader, "u_seismicParams");
    locSeismicProfile = GetShaderLocation(shader, "u_seismicProfile");
    locAridBiomeFactor = GetShaderLocation(shader, "u_aridBiomeFactor");
    locStrataStrength = GetShaderLocation(shader, "u_strataStrength");
    locAridGrusColor = GetShaderLocation(shader, "u_aridGrusColor");
    locAridHardpanColor = GetShaderLocation(shader, "u_aridHardpanColor");
    locAridLichenColor = GetShaderLocation(shader, "u_aridLichenColor");
    locVolcanicBiomeFactor = GetShaderLocation(shader, "u_volcanicBiomeFactor");
    locMagmaGlowStrength = GetShaderLocation(shader, "u_magmaGlowStrength");
    locVolcanicAshColor = GetShaderLocation(shader, "u_volcanicAshColor");
    locVolcanicScoriaColor = GetShaderLocation(shader, "u_volcanicScoriaColor");
    locVolcanicSulfurColor = GetShaderLocation(shader, "u_volcanicSulfurColor");
    locAlpineBiomeFactor = GetShaderLocation(shader, "u_alpineBiomeFactor");
    locSnowSparkleStrength = GetShaderLocation(shader, "u_snowSparkleStrength");
    locAlpineSnowColor = GetShaderLocation(shader, "u_alpineSnowColor");
    locAlpinePermafrostColor = GetShaderLocation(shader, "u_alpinePermafrostColor");
    locAlpineGlacialIceColor = GetShaderLocation(shader, "u_alpineGlacialIceColor");
    locMetallicBiomeFactor = GetShaderLocation(shader, "u_metallicBiomeFactor");
    locOreVeinStrength = GetShaderLocation(shader, "u_oreVeinStrength");
    locGoldVeinColor = GetShaderLocation(shader, "u_goldVeinColor");
    locSilverVeinColor = GetShaderLocation(shader, "u_silverVeinColor");
    locIronSlateColor = GetShaderLocation(shader, "u_ironSlateColor");
    VFXLight_RegisterShader(shader);

    s_groundShaderId = shader.id;
    s_groundStateShaderId = 0;
    s_groundHabitatDirty = true;
    s_groundBiomeDirty = true;
}

static MapGroundSurface SetupGroundMaterial(Mesh mesh, float width, float depth, float tileSize,
                                            const char *splatMapPath,
                                            const char *grassTexPath,
                                            const char *pathTexPath)
{
    MapGroundSurface ground = {0};
    ground.model = LoadModelFromMesh(mesh);
    if (ground.model.materialCount < 1)
    {
        UnloadModel(ground.model);
        return (MapGroundSurface){0};
    }
    if (ground.model.meshCount > 0)
        GroundLookup_Build(&ground.lookup, &ground.model.meshes[0]);

    // 1. Load Textures with quality-adaptive Anisotropic filtering to keep mobile bandwidth lean
    Texture2D texSplat = ResourceManager_LoadTexture(splatMapPath);
    Texture2D texGrass = MapLoadMippedTexture(grassTexPath, TEXTURE_WRAP_REPEAT);
    Texture2D texPath = MapLoadMippedTexture(pathTexPath, TEXTURE_WRAP_REPEAT);
    const int filterMode = Ground_GetTerrainFilterMode();

    if (texSplat.id != 0)
    {
        SetTextureFilter(texSplat, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(texSplat, TEXTURE_WRAP_CLAMP);
    }
    if (texGrass.id != 0)
        SetTextureFilter(texGrass, filterMode);
    if (texPath.id != 0)
        SetTextureFilter(texPath, filterMode);

    // 2. Initialize Shader & cache all uniform locations once (re-bind if shader is reloaded)
    const int biomeMask = Ground_GetActiveBiomeMask();
    const int shadowQuality = Ground_GetActiveShadowQuality();
    groundShader = Ground_GetOrLoadVariant(biomeMask, shadowQuality);
    if (groundShader.id != 0)
    {
        s_groundLoadedMask = biomeMask;
        s_groundLoadedShadow = shadowQuality;
        Ground_BindActiveShader(groundShader);
    }

    // 3. Assign Shader and Textures to Material
    ground.model.materials[0].shader = groundShader;
    ground.model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = texSplat;  // Slot 0
    ground.model.materials[0].maps[MATERIAL_MAP_SPECULAR].texture = texGrass; // Slot 1
    ground.model.materials[0].maps[MATERIAL_MAP_NORMAL].texture = texPath;    // Slot 2
    MapShadow_AttachMaterial(&ground.model.materials[0]);

    // 4. Upload static slot & tiling uniforms inside explicit BeginShaderMode scope for rlvk
    const float invTile = (tileSize > 1e-6f && isfinite(tileSize)) ? (1.0f / tileSize) : 1.0f;
    float tiling[2] = {width * invTile, depth * invTile};
    ground.tiling = (Vector2){tiling[0], tiling[1]};

    if (groundShader.id != 0)
    {
        BeginShaderMode(groundShader);
        GROUND_UPLOAD_SAMPLER_SLOTS(groundShader);
        if (locGroundTiling >= 0)
            SetShaderValue(groundShader, locGroundTiling, tiling, SHADER_UNIFORM_VEC2);
        EndShaderMode();
    }

    ground.ready = true;
    GroundLookup_Verify(&ground);
    return ground;
}

MapGroundSurface MapProp_CreateGround(float width, float depth, float tileSize,
                                      const char *splatMapPath,
                                      const char *grassTexPath,
                                      const char *pathTexPath)
{
    Mesh mesh = GenMeshPlane(width, depth, 20, 20);
    return SetupGroundMaterial(mesh, width, depth, tileSize, splatMapPath, grassTexPath, pathTexPath);
}

#include "maps/toolkit/map_props_heightfield.inl"

// O(N_tri + N_vert) CSR chunk splitter with stamp-based vertex remapping (zero per-chunk memset/rescans).
static void Ground_BuildChunks(MapGroundSurface *ground, float width, float depth)
{
    ground->chunkCount = 0;
    if (!ground->model.meshes || ground->model.meshCount < 1)
        return;
    const Mesh *src = &ground->model.meshes[0];
    if (!src->vertices || !src->normals || !src->texcoords || !src->indices || src->triangleCount <= 2000)
        return;

    const int G = MAP_GROUND_CHUNK_GRID;
    const int triCount = src->triangleCount;
    const int vertCount = src->vertexCount;
    const float *restrict verts = src->vertices;
    const float *restrict norms = src->normals;
    const float *restrict uvs = src->texcoords;
    const unsigned short *restrict indices = src->indices;

    // Derive actual XZ bounds so both [0, W] heightfields and [-W/2, W/2] meshes partition cleanly.
    float meshMinX = FLT_MAX, meshMaxX = -FLT_MAX;
    float meshMinZ = FLT_MAX, meshMaxZ = -FLT_MAX;
    for (int vi = 0; vi < vertCount; vi++)
    {
        const float vx = verts[vi * 3 + 0];
        const float vz = verts[vi * 3 + 2];
        if (vx < meshMinX)
            meshMinX = vx;
        if (vx > meshMaxX)
            meshMaxX = vx;
        if (vz < meshMinZ)
            meshMinZ = vz;
        if (vz > meshMaxZ)
            meshMaxZ = vz;
    }
    const float spanX = (meshMaxX - meshMinX > 1e-4f) ? (meshMaxX - meshMinX) : width;
    const float spanZ = (meshMaxZ - meshMinZ > 1e-4f) ? (meshMaxZ - meshMinZ) : depth;
    const float invW = (spanX > 1e-4f) ? ((float)G / spanX) : 1.0f;
    const float invD = (spanZ > 1e-4f) ? ((float)G / spanZ) : 1.0f;

    unsigned char *triChunk = (unsigned char *)RL_MALLOC((size_t)triCount * sizeof(unsigned char));
    int *chunkTris = (int *)RL_MALLOC((size_t)triCount * sizeof(int));
    int *vRemap = (int *)RL_MALLOC((size_t)vertCount * sizeof(int));
    int *vStamp = (int *)RL_CALLOC((size_t)vertCount, sizeof(int));
    int *chunkVerts = (int *)RL_MALLOC((size_t)vertCount * sizeof(int));
    if (!triChunk || !chunkTris || !vRemap || !vStamp || !chunkVerts)
    {
        RL_FREE(triChunk);
        RL_FREE(chunkTris);
        RL_FREE(vRemap);
        RL_FREE(vStamp);
        RL_FREE(chunkVerts);
        return;
    }

    int chunkStart[MAP_GROUND_MAX_CHUNKS + 1] = {0};
    for (int t = 0; t < triCount; t++)
    {
        const unsigned short *ids = &indices[t * 3];
        const float cx = (verts[ids[0] * 3 + 0] + verts[ids[1] * 3 + 0] + verts[ids[2] * 3 + 0]) * (1.0f / 3.0f);
        const float cz = (verts[ids[0] * 3 + 2] + verts[ids[1] * 3 + 2] + verts[ids[2] * 3 + 2]) * (1.0f / 3.0f);
        int gx = (int)((cx - meshMinX) * invW);
        int gz = (int)((cz - meshMinZ) * invD);
        if (gx < 0)
            gx = 0;
        if (gx >= G)
            gx = G - 1;
        if (gz < 0)
            gz = 0;
        if (gz >= G)
            gz = G - 1;
        const int c = gz * G + gx;
        triChunk[t] = (unsigned char)c;
        chunkStart[c + 1]++;
    }

    for (int c = 0; c < MAP_GROUND_MAX_CHUNKS; c++)
        chunkStart[c + 1] += chunkStart[c];

    int chunkCursor[MAP_GROUND_MAX_CHUNKS];
    memcpy(chunkCursor, chunkStart, sizeof(chunkCursor));
    for (int t = 0; t < triCount; t++)
    {
        const int c = triChunk[t];
        chunkTris[chunkCursor[c]++] = t;
    }

    for (int c = 0; c < MAP_GROUND_MAX_CHUNKS; c++)
    {
        const int tBegin = chunkStart[c];
        const int tEnd = chunkStart[c + 1];
        const int cTriCount = tEnd - tBegin;
        if (cTriCount <= 0)
            continue;

        const int stamp = c + 1;
        int usedVerts = 0;
        for (int ti = tBegin; ti < tEnd; ti++)
        {
            const unsigned short *ids = &indices[chunkTris[ti] * 3];
            for (int k = 0; k < 3; k++)
            {
                const int vi = ids[k];
                if (vStamp[vi] != stamp)
                {
                    vStamp[vi] = stamp;
                    vRemap[vi] = usedVerts;
                    chunkVerts[usedVerts++] = vi;
                }
            }
        }
        if (usedVerts <= 0 || usedVerts > 65535)
            continue;

        Mesh cm = {0};
        cm.vertexCount = usedVerts;
        cm.triangleCount = cTriCount;
        cm.vertices = (float *)MemAlloc((unsigned int)usedVerts * 3u * sizeof(float));
        cm.normals = (float *)MemAlloc((unsigned int)usedVerts * 3u * sizeof(float));
        cm.texcoords = (float *)MemAlloc((unsigned int)usedVerts * 2u * sizeof(float));
        cm.indices = (unsigned short *)MemAlloc((unsigned int)cTriCount * 3u * sizeof(unsigned short));
        if (!cm.vertices || !cm.normals || !cm.texcoords || !cm.indices)
        {
            MemFree(cm.vertices);
            MemFree(cm.normals);
            MemFree(cm.texcoords);
            MemFree(cm.indices);
            continue;
        }

        Vector3 bmin = {FLT_MAX, FLT_MAX, FLT_MAX};
        Vector3 bmax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (int dst = 0; dst < usedVerts; dst++)
        {
            const int vi = chunkVerts[dst];
            const float vx = verts[vi * 3 + 0];
            const float vy = verts[vi * 3 + 1];
            const float vz = verts[vi * 3 + 2];
            cm.vertices[dst * 3 + 0] = vx;
            cm.vertices[dst * 3 + 1] = vy;
            cm.vertices[dst * 3 + 2] = vz;
            cm.normals[dst * 3 + 0] = norms[vi * 3 + 0];
            cm.normals[dst * 3 + 1] = norms[vi * 3 + 1];
            cm.normals[dst * 3 + 2] = norms[vi * 3 + 2];
            cm.texcoords[dst * 2 + 0] = uvs[vi * 2 + 0];
            cm.texcoords[dst * 2 + 1] = uvs[vi * 2 + 1];
            if (vx < bmin.x)
                bmin.x = vx;
            if (vy < bmin.y)
                bmin.y = vy;
            if (vz < bmin.z)
                bmin.z = vz;
            if (vx > bmax.x)
                bmax.x = vx;
            if (vy > bmax.y)
                bmax.y = vy;
            if (vz > bmax.z)
                bmax.z = vz;
        }

        int iCursor = 0;
        for (int ti = tBegin; ti < tEnd; ti++)
        {
            const unsigned short *ids = &indices[chunkTris[ti] * 3];
            cm.indices[iCursor++] = (unsigned short)vRemap[ids[0]];
            cm.indices[iCursor++] = (unsigned short)vRemap[ids[1]];
            cm.indices[iCursor++] = (unsigned short)vRemap[ids[2]];
        }

        UploadMesh(&cm, false);
        const Vector3 center = {(bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f};
        float rSq = 0.0f;
        for (int dst = 0; dst < usedVerts; dst++)
        {
            const float dx = cm.vertices[dst * 3 + 0] - center.x;
            const float dy = cm.vertices[dst * 3 + 1] - center.y;
            const float dz = cm.vertices[dst * 3 + 2] - center.z;
            const float d = dx * dx + dy * dy + dz * dz;
            if (d > rSq)
                rSq = d;
        }
        ground->chunks[ground->chunkCount++] = (MapGroundChunk){
            .mesh = cm,
            .center = center,
            .radius = sqrtf(rSq) + 0.5f, // +0.5m margin for seismic vertex displacement
            .halfExtents = Vector3Scale(Vector3Subtract(bmax, bmin), 0.5f),
        };
    }

    RL_FREE(triChunk);
    RL_FREE(chunkTris);
    RL_FREE(vRemap);
    RL_FREE(vStamp);
    RL_FREE(chunkVerts);
}

static MapGroundSurface Ground_CreateHeightfieldTiledFromImage(Image image, float width, float depth,
                                                               float totalHeight, float cliffDepth, float tileSize,
                                                               const char *splatMapPath, const char *grassTexPath,
                                                               const char *pathTexPath)
{
    if (!image.data || image.width < 2 || image.height < 2 ||
        !isfinite(width) || !isfinite(depth) || !isfinite(totalHeight) || !isfinite(cliffDepth) ||
        width <= 1e-6f || depth <= 1e-6f || totalHeight < 0.0f ||
        (size_t)image.width > (size_t)INT_MAX / (size_t)image.height ||
        image.width > INT_MAX / MAP_GROUND_CHUNK_GRID || image.height > INT_MAX / MAP_GROUND_CHUNK_GRID)
    {
        if (image.data)
            UnloadImage(image);
        return (MapGroundSurface){0};
    }

    const int w = image.width;
    const int h = image.height;
    Color *pixels = LoadImageColors(image);
    UnloadImage(image);
    if (!pixels)
        return (MapGroundSurface){0};

    const size_t totalPx = (size_t)w * (size_t)h;
    unsigned short *heights = (unsigned short *)RL_MALLOC(totalPx * sizeof(unsigned short));
    if (!heights)
    {
        UnloadImageColors(pixels);
        return (MapGroundSurface){0};
    }
    for (size_t i = 0; i < totalPx; i++)
        heights[i] = (unsigned short)((unsigned int)pixels[i].r * 256u + (unsigned int)pixels[i].g);
    UnloadImageColors(pixels);

    // Build a minimal 1-tri placeholder model to own the shared Material & textures
    Mesh dummy = GenMeshPlane(1.0f, 1.0f, 1, 1);
    MapGroundSurface ground = SetupGroundMaterial(dummy, width, depth, tileSize, splatMapPath, grassTexPath, pathTexPath);
    if (!ground.ready)
    {
        RL_FREE(heights);
        return (MapGroundSurface){0};
    }
    ground.drawOffset = (Vector3){-width * 0.5f, -cliffDepth, -depth * 0.5f};

    // Full-resolution O(1) heightfield grid lookup
    GroundLookup_Free(&ground.lookup);
    ground.lookup.hfHeights = heights;
    ground.lookup.hfW = w;
    ground.lookup.hfH = h;
    ground.lookup.hfWidth = width;
    ground.lookup.hfDepth = depth;
    ground.lookup.hfTotalHeight = totalHeight;
    ground.lookup.hfPacked16 = true;
    ground.lookup.built = true;

    const float scaleY = totalHeight * (1.0f / 65535.0f);
    const float invWm1 = 1.0f / (float)(w - 1);
    const float invHm1 = 1.0f / (float)(h - 1);
    const float dxStep = width * invWm1;
    const float dzStep = depth * invHm1;

    const int G = MAP_GROUND_CHUNK_GRID;

    // Guard against 16-bit index overflow (e.g. 2048x2048 / 8 = 257x257 = 66049 > 65535).
    // Uses one uniform step across all tiles so adjacent chunk borders share identical vertices.
    int maxTileSpanX = 0, maxTileSpanZ = 0;
    for (int gIdx = 0; gIdx < G; gIdx++)
    {
        const int sx = ((gIdx + 1) * (w - 1)) / G - (gIdx * (w - 1)) / G;
        const int sz = ((gIdx + 1) * (h - 1)) / G - (gIdx * (h - 1)) / G;
        if (sx > maxTileSpanX)
            maxTileSpanX = sx;
        if (sz > maxTileSpanZ)
            maxTileSpanZ = sz;
    }
    int sampleStep = 1;
    while (1)
    {
        const int sw = (maxTileSpanX + sampleStep - 1) / sampleStep + 1;
        const int sh = (maxTileSpanZ + sampleStep - 1) / sampleStep + 1;
        if ((size_t)sw * (size_t)sh <= 65535u)
            break;
        sampleStep++;
    }
    if (sampleStep > 1)
    {
        TraceLog(LOG_WARNING, "GROUND_TILED: %dx%d tile exceeds 16-bit index limit; using visual step=%d (physics lookup stays full-res)",
                 w, h, sampleStep);
    }

    ground.chunkCount = 0;
    for (int gz = 0; gz < G; gz++)
    {
        const int z0 = (gz * (h - 1)) / G;
        const int z1 = ((gz + 1) * (h - 1)) / G;
        const int tw_h = (z1 - z0 + sampleStep - 1) / sampleStep + 1;
        if (tw_h < 2)
            continue;

        for (int gx = 0; gx < G; gx++)
        {
            const int x0 = (gx * (w - 1)) / G;
            const int x1 = ((gx + 1) * (w - 1)) / G;
            const int tw_w = (x1 - x0 + sampleStep - 1) / sampleStep + 1;
            if (tw_w < 2)
                continue;

            Mesh cm = {0};
            cm.vertexCount = tw_w * tw_h;
            cm.triangleCount = (tw_w - 1) * (tw_h - 1) * 2;
            cm.vertices = (float *)MemAlloc((unsigned int)cm.vertexCount * 3u * sizeof(float));
            cm.normals = (float *)MemAlloc((unsigned int)cm.vertexCount * 3u * sizeof(float));
            cm.texcoords = (float *)MemAlloc((unsigned int)cm.vertexCount * 2u * sizeof(float));
            cm.indices = (unsigned short *)MemAlloc((unsigned int)cm.triangleCount * 3u * sizeof(unsigned short));
            if (!cm.vertices || !cm.normals || !cm.texcoords || !cm.indices)
            {
                MemFree(cm.vertices);
                MemFree(cm.normals);
                MemFree(cm.texcoords);
                MemFree(cm.indices);
                MapProp_UnloadGround(&ground);
                return (MapGroundSurface){0};
            }

            for (int lz = 0; lz < tw_h; lz++)
            {
                int iz = z0 + lz * sampleStep;
                if (iz > z1)
                    iz = z1;
                const int iz0 = (iz > 0) ? iz - 1 : iz;
                const int iz1 = (iz < h - 1) ? iz + 1 : iz;
                const float invSpanZ = 1.0f / fmaxf((float)(iz1 - iz0) * dzStep, 1e-4f);
                const float v = (float)iz * invHm1;
                const float vz = v * depth;

                for (int lx = 0; lx < tw_w; lx++)
                {
                    int ix = x0 + lx * sampleStep;
                    if (ix > x1)
                        ix = x1;
                    const int ix0 = (ix > 0) ? ix - 1 : ix;
                    const int ix1 = (ix < w - 1) ? ix + 1 : ix;
                    const float invSpanX = 1.0f / fmaxf((float)(ix1 - ix0) * dxStep, 1e-4f);
                    const float u = (float)ix * invWm1;

                    const float vx = u * width;
                    const float vy = (float)heights[iz * w + ix] * scaleY;
                    const int vi = lz * tw_w + lx;
                    cm.vertices[vi * 3 + 0] = vx;
                    cm.vertices[vi * 3 + 1] = vy;
                    cm.vertices[vi * 3 + 2] = vz;
                    cm.texcoords[vi * 2 + 0] = u;
                    cm.texcoords[vi * 2 + 1] = v;

                    const float hL = (float)heights[iz * w + ix0] * scaleY;
                    const float hR = (float)heights[iz * w + ix1] * scaleY;
                    const float hD = (float)heights[iz0 * w + ix] * scaleY;
                    const float hU = (float)heights[iz1 * w + ix] * scaleY;
                    const float nx = -(hR - hL) * invSpanX;
                    const float nz = -(hU - hD) * invSpanZ;
                    const float invLen = 1.0f / sqrtf(nx * nx + 1.0f + nz * nz);
                    cm.normals[vi * 3 + 0] = nx * invLen;
                    cm.normals[vi * 3 + 1] = invLen;
                    cm.normals[vi * 3 + 2] = nz * invLen;
                }
            }

            Vector3 bmin = {FLT_MAX, FLT_MAX, FLT_MAX};
            Vector3 bmax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
            int idxCursor = 0;
            const bool skipAbyss = (totalHeight >= 15.0f);
            for (int lz = 0; lz < tw_h - 1; lz++)
            {
                for (int lx = 0; lx < tw_w - 1; lx++)
                {
                    const int a = lz * tw_w + lx;
                    const int b = a + tw_w;
                    const int c = a + 1;
                    const int d = b + 1;
                    const float ya = cm.vertices[a * 3 + 1];
                    const float yb = cm.vertices[b * 3 + 1];
                    const float yc = cm.vertices[c * 3 + 1];
                    const float yd = cm.vertices[d * 3 + 1];
                    if (skipAbyss && (ya <= 0.75f && yb <= 0.75f && yc <= 0.75f && yd <= 0.75f))
                        continue;

                    cm.indices[idxCursor++] = (unsigned short)a;
                    cm.indices[idxCursor++] = (unsigned short)b;
                    cm.indices[idxCursor++] = (unsigned short)d;
                    cm.indices[idxCursor++] = (unsigned short)a;
                    cm.indices[idxCursor++] = (unsigned short)d;
                    cm.indices[idxCursor++] = (unsigned short)c;

                    // Compute tight bounds strictly over rendered (non-abyss) quad corners.
                    const int qv[4] = {a, b, c, d};
                    for (int k = 0; k < 4; k++)
                    {
                        const float *vp = &cm.vertices[qv[k] * 3];
                        if (vp[0] < bmin.x)
                            bmin.x = vp[0];
                        if (vp[1] < bmin.y)
                            bmin.y = vp[1];
                        if (vp[2] < bmin.z)
                            bmin.z = vp[2];
                        if (vp[0] > bmax.x)
                            bmax.x = vp[0];
                        if (vp[1] > bmax.y)
                            bmax.y = vp[1];
                        if (vp[2] > bmax.z)
                            bmax.z = vp[2];
                    }
                }
            }
            cm.triangleCount = idxCursor / 3;
            if (cm.triangleCount <= 0)
            {
                MemFree(cm.vertices);
                MemFree(cm.normals);
                MemFree(cm.texcoords);
                MemFree(cm.indices);
                continue;
            }

            UploadMesh(&cm, false);
            const Vector3 center = {(bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f};
            const Vector3 half = {(bmax.x - bmin.x) * 0.5f, (bmax.y - bmin.y) * 0.5f, (bmax.z - bmin.z) * 0.5f};
            ground.chunks[ground.chunkCount++] = (MapGroundChunk){
                .mesh = cm,
                .center = center,
                .radius = sqrtf(half.x * half.x + half.y * half.y + half.z * half.z) + 0.5f,
                .halfExtents = half,
            };
        }
    }

    if (ground.chunkCount <= 0)
    {
        MapProp_UnloadGround(&ground);
        return (MapGroundSurface){0};
    }

    ground.ready = true;
    TraceLog(LOG_INFO, "GROUND_TILED: grid=%dx%d chunks=%d size=%.1fx%.1fm", w, h, ground.chunkCount, width, depth);
    return ground;
}

MapGroundSurface MapProp_CreateGroundHeightfieldTiled(const char *heightmapPath, float width, float depth,
                                                      float totalHeight, float cliffDepth, float tileSize,
                                                      const char *splatMapPath, const char *grassTexPath,
                                                      const char *pathTexPath)
{
    Image image = LoadImage(heightmapPath);
    if (!image.data || image.width < 2 || image.height < 2)
    {
        if (image.data)
            UnloadImage(image);
        TraceLog(LOG_WARNING, "Tiled heightfield load failed: %s", heightmapPath ? heightmapPath : "(null)");
        return (MapGroundSurface){0};
    }
    return Ground_CreateHeightfieldTiledFromImage(image, width, depth, totalHeight, cliffDepth,
                                                  tileSize, splatMapPath, grassTexPath, pathTexPath);
}

MapGroundSurface MapProp_CreateGroundHeightfield16(const char *heightmapPath, float width, float depth,
                                                   float totalHeight, float cliffDepth, float tileSize,
                                                   const char *splatMapPath, const char *grassTexPath,
                                                   const char *pathTexPath)
{
    Image image = LoadImage(heightmapPath);
    if (!image.data || image.width < 2 || image.height < 2)
    {
        if (image.data)
            UnloadImage(image);
        TraceLog(LOG_WARNING, "Packed heightfield load failed: %s", heightmapPath ? heightmapPath : "(null)");
        return (MapGroundSurface){0};
    }
    if ((size_t)image.width * (size_t)image.height > 65535u)
    {
        // Pass the already-decoded image directly instead of reloading from disk.
        return Ground_CreateHeightfieldTiledFromImage(image, width, depth, totalHeight, cliffDepth,
                                                      tileSize, splatMapPath, grassTexPath, pathTexPath);
    }
    const char *legacy = getenv("WUXING_GROUND_MESH");
    Mesh mesh = Ground_CreateIndexedHeightfield(image, (Vector3){width, totalHeight, depth},
                                                true, !legacy || strcmp(legacy, "legacy") != 0);
    UnloadImage(image);
    if (!mesh.vertices)
    {
        TraceLog(LOG_WARNING, "Packed heightfield load failed: %s", heightmapPath ? heightmapPath : "(null)");
        return (MapGroundSurface){0};
    }
    TraceLog(LOG_INFO, "GROUND_MESH: vertices=%d triangles=%d indexed=%d", mesh.vertexCount,
             mesh.triangleCount, mesh.indices != NULL);
    MapGroundSurface ground = SetupGroundMaterial(mesh, width, depth, tileSize, splatMapPath, grassTexPath, pathTexPath);
    ground.drawOffset = (Vector3){-width * 0.5f, -cliffDepth, -depth * 0.5f};
    Ground_BuildChunks(&ground, width, depth);
    return ground;
}

MapGroundSurface MapProp_CreateGroundHeightmapEx(const char *heightmapPath, float width, float depth,
                                                 float totalHeight, float cliffDepth, float tileSize,
                                                 const char *splatMapPath,
                                                 const char *grassTexPath,
                                                 const char *pathTexPath)
{
    Image heightmapImg = LoadImage(heightmapPath);
    if (!heightmapImg.data || heightmapImg.width < 2 || heightmapImg.height < 2)
    {
        if (heightmapImg.data)
            UnloadImage(heightmapImg);
        TraceLog(LOG_WARNING, "Heightmap load failed: %s", heightmapPath ? heightmapPath : "(null)");
        return (MapGroundSurface){0};
    }

    Mesh mesh = GenMeshHeightmap(heightmapImg, (Vector3){width, totalHeight, depth});
    if (!mesh.vertices || mesh.vertexCount < 3)
    {
        UnloadImage(heightmapImg);
        UnloadMesh(mesh);
        return (MapGroundSurface){0};
    }

    if (mesh.normals != NULL && heightmapImg.width > 1 && heightmapImg.height > 1 &&
        mesh.triangleCount > 0 && width > 1e-4f && depth > 1e-4f)
    {
        const int mapX = heightmapImg.width;
        const int mapZ = heightmapImg.height;
        const int totalGrid = mapX * mapZ;
        Vector3 *gridNormals = (Vector3 *)MemAlloc((unsigned int)totalGrid * sizeof(Vector3));
        if (gridNormals != NULL)
        {
            memset(gridNormals, 0, (size_t)totalGrid * sizeof(Vector3));
            const float scaleX = (float)(mapX - 1) / width;
            const float scaleZ = (float)(mapZ - 1) / depth;
            const float *restrict verts = mesh.vertices;
            float *restrict norms = mesh.normals;

            for (int t = 0; t < mesh.triangleCount; t++)
            {
                const int b = t * 9;
                const float ax = verts[b + 0], ay = verts[b + 1], az = verts[b + 2];
                const float bx = verts[b + 3], by = verts[b + 4], bz = verts[b + 5];
                const float cx = verts[b + 6], cy = verts[b + 7], cz = verts[b + 8];
                const float e1x = bx - ax, e1y = by - ay, e1z = bz - az;
                const float e2x = cx - ax, e2y = cy - ay, e2z = cz - az;
                float fnx = e1y * e2z - e1z * e2y;
                float fny = e1z * e2x - e1x * e2z;
                float fnz = e1x * e2y - e1y * e2x;
                if (fny < 0.0f)
                {
                    fnx = -fnx;
                    fny = -fny;
                    fnz = -fnz;
                }

                for (int k = 0; k < 3; k++)
                {
                    const float vx = verts[b + k * 3 + 0];
                    const float vz = verts[b + k * 3 + 2];
                    const int ix = (int)(vx * scaleX + 0.5f);
                    const int iz = (int)(vz * scaleZ + 0.5f);
                    if (ix >= 0 && ix < mapX && iz >= 0 && iz < mapZ)
                    {
                        const int gIdx = iz * mapX + ix;
                        gridNormals[gIdx].x += fnx;
                        gridNormals[gIdx].y += fny;
                        gridNormals[gIdx].z += fnz;
                    }
                }
            }

            for (int gIdx = 0; gIdx < totalGrid; gIdx++)
            {
                const Vector3 n = gridNormals[gIdx];
                const float lenSq = n.x * n.x + n.y * n.y + n.z * n.z;
                if (lenSq > 1e-6f)
                {
                    const float invLen = 1.0f / sqrtf(lenSq);
                    gridNormals[gIdx] = (Vector3){n.x * invLen, n.y * invLen, n.z * invLen};
                }
                else
                {
                    gridNormals[gIdx] = (Vector3){0.0f, 1.0f, 0.0f};
                }
            }

            for (int i = 0; i < mesh.vertexCount; i++)
            {
                const float vx = verts[i * 3 + 0];
                const float vz = verts[i * 3 + 2];
                const int ix = (int)(vx * scaleX + 0.5f);
                const int iz = (int)(vz * scaleZ + 0.5f);
                if (ix >= 0 && ix < mapX && iz >= 0 && iz < mapZ)
                {
                    const Vector3 n = gridNormals[iz * mapX + ix];
                    norms[i * 3 + 0] = n.x;
                    norms[i * 3 + 1] = n.y;
                    norms[i * 3 + 2] = n.z;
                }
            }
            MemFree(gridNormals);
            UpdateMeshBuffer(mesh, 2, mesh.normals, mesh.vertexCount * 3 * (int)sizeof(float), 0);
        }
    }

    UnloadImage(heightmapImg);

    MapGroundSurface result = SetupGroundMaterial(mesh, width, depth, tileSize, splatMapPath, grassTexPath, pathTexPath);
    result.drawOffset = (Vector3){-width * 0.5f, -cliffDepth, -depth * 0.5f};
    return result;
}

MapGroundSurface MapProp_CreateGroundHeightmap(const char *heightmapPath, float width, float depth,
                                               float cliffDepth, float tileSize,
                                               const char *splatMapPath,
                                               const char *grassTexPath,
                                               const char *pathTexPath)
{
    return MapProp_CreateGroundHeightmapEx(heightmapPath, width, depth, cliffDepth, cliffDepth,
                                           tileSize, splatMapPath, grassTexPath, pathTexPath);
}

float MapProp_SampleGroundHeight(const MapGroundSurface *ground, Vector3 worldCenter, float x, float z)
{
    if (!ground || !ground->ready || ground->model.meshCount < 1 || !isfinite(x) || !isfinite(z))
        return worldCenter.y;

    const Vector3 pos = {
        worldCenter.x + ground->drawOffset.x,
        worldCenter.y + ground->drawOffset.y,
        worldCenter.z + ground->drawOffset.z,
    };

    float ly;
    if (GroundLookup_Sample(&ground->lookup, x - pos.x, z - pos.z, &ly, NULL))
        return ly + pos.y;
    if (ground->lookup.built)
        return worldCenter.y;

    const Matrix transform = MatrixTranslate(pos.x, pos.y, pos.z);
    const Ray ray = {(Vector3){x, worldCenter.y + 1000.0f, z}, (Vector3){0.0f, -1.0f, 0.0f}};
    const RayCollision hit = GetRayCollisionMesh(ray, ground->model.meshes[0], transform);
    if (hit.hit)
        return hit.point.y;

    return worldCenter.y;
}

bool MapProp_SampleGroundSurface(const MapGroundSurface *ground, Vector3 worldCenter,
                                 float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    if (outPosition)
        *outPosition = (Vector3){x, worldCenter.y, z};
    if (outNormal)
        *outNormal = (Vector3){0.0f, 1.0f, 0.0f};
    if (!ground || !ground->ready || ground->model.meshCount < 1 || !isfinite(x) || !isfinite(z))
        return false;

    const Vector3 pos = {
        worldCenter.x + ground->drawOffset.x,
        worldCenter.y + ground->drawOffset.y,
        worldCenter.z + ground->drawOffset.z,
    };

    float ly;
    Vector3 ln;
    if (GroundLookup_Sample(&ground->lookup, x - pos.x, z - pos.z, &ly, outNormal ? &ln : NULL))
    {
        if (outPosition)
            *outPosition = (Vector3){x, ly + pos.y, z};
        if (outNormal)
            *outNormal = ln;
        return true;
    }
    if (ground->lookup.built)
        return false;

    const Ray ray = {(Vector3){x, worldCenter.y + 1000.0f, z}, (Vector3){0.0f, -1.0f, 0.0f}};
    const RayCollision hit = GetRayCollisionMesh(ray, ground->model.meshes[0],
                                                 MatrixTranslate(pos.x, pos.y, pos.z));
    if (!hit.hit)
        return false;
    if (outPosition)
        *outPosition = hit.point;
    if (outNormal)
        *outNormal = Vector3Normalize(hit.normal);
    return true;
}

void MapProp_DrawGround(const MapGroundSurface *ground, Vector3 worldCenter)
{
    if (!ground || !ground->ready || ground->model.materialCount < 1 || groundShader.id == 0)
        return;

    BeginShaderMode(groundShader);
    const bool firstShaderBind = (s_groundStateShaderId != groundShader.id);
    if (firstShaderBind)
    {
        s_groundStateShaderId = groundShader.id;
        s_groundCachedReliefEnabled = -1;
        s_groundCachedDebrisEnabled = -1;
        s_groundCachedRockEnabled = -1;
        s_groundCachedEcologyEnabled = -1;
        s_groundCachedWetness = -1.0f;
        s_groundHabitatDirty = true;
        s_groundBiomeDirty = true;
    }

    const Vector4 islandShape = {ground->boundary.cornerRadius, ground->boundary.mistWidth, ground->boundary.groundInset, 0.0f};
    if (firstShaderBind || !Ground_Vec4Eq(ground->boundary.rect, s_groundCachedIslandRect))
    {
        if (locIslandRect >= 0)
            SetShaderValue(groundShader, locIslandRect, &ground->boundary.rect, SHADER_UNIFORM_VEC4);
        s_groundCachedIslandRect = ground->boundary.rect;
    }
    if (firstShaderBind || !Ground_Vec4Eq(islandShape, s_groundCachedIslandShape))
    {
        if (locIslandShape >= 0)
            SetShaderValue(groundShader, locIslandShape, &islandShape, SHADER_UNIFORM_VEC4);
        s_groundCachedIslandShape = islandShape;
    }

    const unsigned int defaultTexId = rlGetTextureIdDefault();
    const EnvCloudShadowFrame cloud = Environment_GetCloudShadowFrame();
    rlActiveTextureSlot(GROUND_CLOUD_TEXTURE_SLOT);
    rlEnableTexture(cloud.noiseTexture.id ? cloud.noiseTexture.id : defaultTexId);
    rlActiveTextureSlot(GROUND_RELIEF_TEXTURE_SLOT);
    rlEnableTexture(ground->reliefTexture.id ? ground->reliefTexture.id : defaultTexId);
    rlActiveTextureSlot(GROUND_DEBRIS_TEXTURE_SLOT);
    rlEnableTexture(ground->debrisTexture.id ? ground->debrisTexture.id : defaultTexId);

    const int ecologyEnabled = (ground->ecology && ground->ecology->ready)
                                   ? (ground->ecology->hasMeadowCoverage ? 2 : 1) : 0;
    rlActiveTextureSlot(GROUND_ECOLOGY_TEXTURE_SLOT);
    rlEnableTexture((ecologyEnabled && ground->ecology->habitatTexture.id)
                        ? ground->ecology->habitatTexture.id
                        : defaultTexId);
    rlActiveTextureSlot(GROUND_ECOLOGY_DIST_TEXTURE_SLOT);
    rlEnableTexture((ecologyEnabled && ground->ecology->distanceTexture.id)
                        ? ground->ecology->distanceTexture.id
                        : defaultTexId);

    const int rockEnabled = (ground->rockTexture.id != 0) ? 1 : 0;
    rlActiveTextureSlot(GROUND_ROCK_TEXTURE_SLOT);
    rlEnableTexture(rockEnabled ? ground->rockTexture.id : defaultTexId);
    rlActiveTextureSlot(GROUND_ROCK_NORMAL_SLOT);
    rlEnableTexture((rockEnabled && ground->rockNormalTexture.id) ? ground->rockNormalTexture.id : defaultTexId);
    rlActiveTextureSlot(0);

    const int reliefEnabled = (ground->reliefTexture.id != 0) ? 1 : 0;
    if (s_groundCachedReliefEnabled != reliefEnabled)
    {
        if (locGroundReliefEnabled >= 0)
            SetShaderValue(groundShader, locGroundReliefEnabled, &reliefEnabled, SHADER_UNIFORM_INT);
        s_groundCachedReliefEnabled = reliefEnabled;
    }
    const int debrisEnabled = (ground->debrisTexture.id != 0) ? 1 : 0;
    if (s_groundCachedDebrisEnabled != debrisEnabled)
    {
        if (locGroundDebrisEnabled >= 0)
            SetShaderValue(groundShader, locGroundDebrisEnabled, &debrisEnabled, SHADER_UNIFORM_INT);
        s_groundCachedDebrisEnabled = debrisEnabled;
    }
    if (s_groundCachedRockEnabled != rockEnabled)
    {
        if (locGroundRockEnabled >= 0)
            SetShaderValue(groundShader, locGroundRockEnabled, &rockEnabled, SHADER_UNIFORM_INT);
        s_groundCachedRockEnabled = rockEnabled;
    }
    if (firstShaderBind || !Ground_Vec2Eq(ground->tiling, s_groundCachedTiling))
    {
        if (locGroundTiling >= 0)
            SetShaderValue(groundShader, locGroundTiling, &ground->tiling, SHADER_UNIFORM_VEC2);
        s_groundCachedTiling = ground->tiling;
    }
    if (locGroundCloudUV >= 0 && (firstShaderBind || !Ground_Vec4Eq(cloud.uvTransform, s_groundCachedCloudUV)))
    {
        SetShaderValue(groundShader, locGroundCloudUV, &cloud.uvTransform, SHADER_UNIFORM_VEC4);
        s_groundCachedCloudUV = cloud.uvTransform;
    }
    if (locGroundCloudShape >= 0 && (firstShaderBind || !Ground_Vec4Eq(cloud.shape, s_groundCachedCloudShape)))
    {
        SetShaderValue(groundShader, locGroundCloudShape, &cloud.shape, SHADER_UNIFORM_VEC4);
        s_groundCachedCloudShape = cloud.shape;
    }
    if (locGroundCloudProjection >= 0 && (firstShaderBind || !Ground_Vec2Eq(cloud.projection, s_groundCachedCloudProj)))
    {
        SetShaderValue(groundShader, locGroundCloudProjection, &cloud.projection, SHADER_UNIFORM_VEC2);
        s_groundCachedCloudProj = cloud.projection;
    }

    if (s_groundCachedEcologyEnabled != ecologyEnabled)
    {
        if (locEcologyEnabled >= 0)
            SetShaderValue(groundShader, locEcologyEnabled, &ecologyEnabled, SHADER_UNIFORM_INT);
        s_groundCachedEcologyEnabled = ecologyEnabled;
    }
    if (ecologyEnabled && locEcologyRect >= 0 &&
        (firstShaderBind || !Ground_Vec4Eq(ground->ecology->rect, s_groundCachedEcologyRect)))
    {
        SetShaderValue(groundShader, locEcologyRect, &ground->ecology->rect, SHADER_UNIFORM_VEC4);
        s_groundCachedEcologyRect = ground->ecology->rect;
    }

    const Vector3 lightDir = Environment_GetSunDirection();
    const Color sunCol = Environment_GetSunColor();
    const Color ambCol = Environment_GetAmbientColor();

    const float sunScale = Environment_GetSunIntensity() * (1.0f / 255.0f);
    const Vector4 sunColVec = {
        (float)sunCol.r * sunScale,
        (float)sunCol.g * sunScale,
        (float)sunCol.b * sunScale,
        (float)sunCol.a * (1.0f / 255.0f)};
    const Vector4 ambColVec = {
        (float)ambCol.r * (1.0f / 255.0f),
        (float)ambCol.g * (1.0f / 255.0f),
        (float)ambCol.b * (1.0f / 255.0f),
        (float)ambCol.a * (1.0f / 255.0f)};

    if (locLightDir >= 0 && (firstShaderBind || !Ground_Vec3Eq(lightDir, s_groundCachedLightDir)))
    {
        SetShaderValue(groundShader, locLightDir, &lightDir, SHADER_UNIFORM_VEC3);
        s_groundCachedLightDir = lightDir;
    }
    if (locLightColor >= 0 && (firstShaderBind || !Ground_Vec4Eq(sunColVec, s_groundCachedLightCol)))
    {
        SetShaderValue(groundShader, locLightColor, &sunColVec, SHADER_UNIFORM_VEC4);
        s_groundCachedLightCol = sunColVec;
    }
    if (locAmbientColor >= 0 && (firstShaderBind || !Ground_Vec4Eq(ambColVec, s_groundCachedAmbCol)))
    {
        SetShaderValue(groundShader, locAmbientColor, &ambColVec, SHADER_UNIFORM_VEC4);
        s_groundCachedAmbCol = ambColVec;
    }
    if (locViewPos >= 0 && (firstShaderBind || !Ground_Vec3Eq(camera.position, s_groundCachedViewPos)))
    {
        SetShaderValue(groundShader, locViewPos, &camera.position, SHADER_UNIFORM_VEC3);
        s_groundCachedViewPos = camera.position;
    }
    if (locTime >= 0)
    {
        const float timeVal = (float)fmod(MapProp_GetRenderTime(), 3600.0);
        SetShaderValue(groundShader, locTime, &timeVal, SHADER_UNIFORM_FLOAT);
    }

    if (s_groundHabitatDirty)
    {
        if (locPathSegCount >= 0)
            SetShaderValue(groundShader, locPathSegCount, &s_groundPathSegCount, SHADER_UNIFORM_INT);
        if (locPathSegs >= 0 && s_groundPathSegCount > 0)
            SetShaderValueV(groundShader, locPathSegs, s_groundPathSegs, SHADER_UNIFORM_VEC4, s_groundPathSegCount);
        if (locLakeParams >= 0)
            SetShaderValue(groundShader, locLakeParams, &s_groundLakeParams, SHADER_UNIFORM_VEC4);
        s_groundHabitatDirty = false;
    }

    if (s_groundBiomeDirty)
    {
        if (locAridBiomeFactor >= 0)
            SetShaderValue(groundShader, locAridBiomeFactor, &s_groundBiomeProfile.aridFactor, SHADER_UNIFORM_FLOAT);
        if (locStrataStrength >= 0)
            SetShaderValue(groundShader, locStrataStrength, &s_groundBiomeProfile.strataStrength, SHADER_UNIFORM_FLOAT);
        if (locAridGrusColor >= 0)
            SetShaderValue(groundShader, locAridGrusColor, &s_groundBiomeProfile.grusColor, SHADER_UNIFORM_VEC3);
        if (locAridHardpanColor >= 0)
            SetShaderValue(groundShader, locAridHardpanColor, &s_groundBiomeProfile.hardpanColor, SHADER_UNIFORM_VEC3);
        if (locAridLichenColor >= 0)
            SetShaderValue(groundShader, locAridLichenColor, &s_groundBiomeProfile.lichenColor, SHADER_UNIFORM_VEC3);
        if (locVolcanicBiomeFactor >= 0)
            SetShaderValue(groundShader, locVolcanicBiomeFactor, &s_groundBiomeProfile.volcanicFactor, SHADER_UNIFORM_FLOAT);
        if (locMagmaGlowStrength >= 0)
            SetShaderValue(groundShader, locMagmaGlowStrength, &s_groundBiomeProfile.magmaGlowStrength, SHADER_UNIFORM_FLOAT);
        if (locVolcanicAshColor >= 0)
            SetShaderValue(groundShader, locVolcanicAshColor, &s_groundBiomeProfile.ashColor, SHADER_UNIFORM_VEC3);
        if (locVolcanicScoriaColor >= 0)
            SetShaderValue(groundShader, locVolcanicScoriaColor, &s_groundBiomeProfile.scoriaColor, SHADER_UNIFORM_VEC3);
        if (locVolcanicSulfurColor >= 0)
            SetShaderValue(groundShader, locVolcanicSulfurColor, &s_groundBiomeProfile.sulfurColor, SHADER_UNIFORM_VEC3);
        if (locAlpineBiomeFactor >= 0)
            SetShaderValue(groundShader, locAlpineBiomeFactor, &s_groundBiomeProfile.alpineFactor, SHADER_UNIFORM_FLOAT);
        if (locSnowSparkleStrength >= 0)
            SetShaderValue(groundShader, locSnowSparkleStrength, &s_groundBiomeProfile.snowSparkleStrength, SHADER_UNIFORM_FLOAT);
        if (locAlpineSnowColor >= 0)
            SetShaderValue(groundShader, locAlpineSnowColor, &s_groundBiomeProfile.snowColor, SHADER_UNIFORM_VEC3);
        if (locAlpinePermafrostColor >= 0)
            SetShaderValue(groundShader, locAlpinePermafrostColor, &s_groundBiomeProfile.permafrostColor, SHADER_UNIFORM_VEC3);
        if (locAlpineGlacialIceColor >= 0)
            SetShaderValue(groundShader, locAlpineGlacialIceColor, &s_groundBiomeProfile.glacialIceColor, SHADER_UNIFORM_VEC3);
        if (locMetallicBiomeFactor >= 0)
            SetShaderValue(groundShader, locMetallicBiomeFactor, &s_groundBiomeProfile.metallicFactor, SHADER_UNIFORM_FLOAT);
        if (locOreVeinStrength >= 0)
            SetShaderValue(groundShader, locOreVeinStrength, &s_groundBiomeProfile.oreVeinStrength, SHADER_UNIFORM_FLOAT);
        if (locGoldVeinColor >= 0)
            SetShaderValue(groundShader, locGoldVeinColor, &s_groundBiomeProfile.goldVeinColor, SHADER_UNIFORM_VEC3);
        if (locSilverVeinColor >= 0)
            SetShaderValue(groundShader, locSilverVeinColor, &s_groundBiomeProfile.silverVeinColor, SHADER_UNIFORM_VEC3);
        if (locIronSlateColor >= 0)
            SetShaderValue(groundShader, locIronSlateColor, &s_groundBiomeProfile.ironSlateColor, SHADER_UNIFORM_VEC3);
        s_groundBiomeDirty = false;
    }

    MapShadow_UpdateShader(groundShader);

    Vector4 seismicOriginDir = {0}, seismicParams = {0}, seismicProfile = {0};
    MapManager_GetGroundWaveParams(&seismicOriginDir, &seismicParams, &seismicProfile);
    if (locSeismicOriginDir >= 0 && (firstShaderBind || !Ground_Vec4Eq(seismicOriginDir, s_groundCachedSeismicOrigin)))
    {
        SetShaderValue(groundShader, locSeismicOriginDir, &seismicOriginDir, SHADER_UNIFORM_VEC4);
        s_groundCachedSeismicOrigin = seismicOriginDir;
    }
    if (locSeismicParams >= 0 && (firstShaderBind || !Ground_Vec4Eq(seismicParams, s_groundCachedSeismicParams)))
    {
        SetShaderValue(groundShader, locSeismicParams, &seismicParams, SHADER_UNIFORM_VEC4);
        s_groundCachedSeismicParams = seismicParams;
    }
    if (locSeismicProfile >= 0 && (firstShaderBind || !Ground_Vec4Eq(seismicProfile, s_groundCachedSeismicProfile)))
    {
        SetShaderValue(groundShader, locSeismicProfile, &seismicProfile, SHADER_UNIFORM_VEC4);
        s_groundCachedSeismicProfile = seismicProfile;
    }

    const GfxQuality q = GfxQuality_Get();
    // Surface detail is independent of shadow filtering and shadow availability.
    if (locGroundDetail >= 0)
    {
        const int detail = q >= GFX_HIGH;
        SetShaderValue(groundShader, locGroundDetail, &detail, SHADER_UNIFORM_INT);
    }
    if (locThinShadowBoost >= 0)
    {
        const float thinShadowBoost = (q >= GFX_HIGH) ? 0.04f : ((q >= GFX_MED) ? 0.02f : 0.0f);
        // MapShadow_UpdateShader resets this shared uniform every draw.
        SetShaderValue(groundShader, locThinShadowBoost, &thinShadowBoost, SHADER_UNIFORM_FLOAT);
    }
    if (locGroundWetness >= 0)
    {
        const float wetness = MapProp_GetWetness();
        if (wetness != s_groundCachedWetness)
        {
            SetShaderValue(groundShader, locGroundWetness, &wetness, SHADER_UNIFORM_FLOAT);
            s_groundCachedWetness = wetness;
        }
    }

    const Vector3 pos = {
        worldCenter.x + ground->drawOffset.x,
        worldCenter.y + ground->drawOffset.y,
        worldCenter.z + ground->drawOffset.z,
    };
    if (locGroundOffset >= 0 && (firstShaderBind || !Ground_Vec3Eq(pos, s_groundCachedOffset)))
    {
        SetShaderValue(groundShader, locGroundOffset, &pos, SHADER_UNIFORM_VEC3);
        s_groundCachedOffset = pos;
    }
    MapShadow_AttachMaterial(&ground->model.materials[0]);

    if (ground->chunkCount > 0)
    {
        MapPropViewFrustum frustum;
        const bool cull = MapProp_BuildViewFrustum(&frustum);
        const Matrix transform = MatrixTranslate(pos.x, pos.y, pos.z);
        const Vector3 camPos = camera.position;
        // The shader moves only Y. Its three positive crests sum to at most 1.92 * amplitude.
        const float verticalPad = (seismicProfile.w > 0.5f && seismicParams.z > 0.0f)
                                      ? fmaxf(0.5f, 2.0f * seismicParams.z) : 0.5f;

        // Collect visible chunks and sort front-to-back to maximize GPU Early-Z rejection on hilly terrain.
        int visIdx[MAP_GROUND_MAX_CHUNKS];
        float visDistSq[MAP_GROUND_MAX_CHUNKS];
        int visCount = 0;
        const int chunkCount = (ground->chunkCount <= MAP_GROUND_MAX_CHUNKS)
                                   ? ground->chunkCount
                                   : MAP_GROUND_MAX_CHUNKS;

        for (int c = 0; c < chunkCount; c++)
        {
            const MapGroundChunk *chunk = &ground->chunks[c];
            const Vector3 wc = {chunk->center.x + pos.x, chunk->center.y + pos.y, chunk->center.z + pos.z};
            const Vector3 half = {chunk->halfExtents.x + 0.01f,
                                  chunk->halfExtents.y + verticalPad, chunk->halfExtents.z + 0.01f};
            if (cull && MapProp_FrustumCullsAABB(&frustum, wc, half))
                continue;

            const float dx = wc.x - camPos.x;
            const float dy = wc.y - camPos.y;
            const float dz = wc.z - camPos.z;
            const float dSq = dx * dx + dy * dy + dz * dz;

            int ins = visCount++;
            while (ins > 0 && visDistSq[ins - 1] > dSq)
            {
                visIdx[ins] = visIdx[ins - 1];
                visDistSq[ins] = visDistSq[ins - 1];
                ins--;
            }
            visIdx[ins] = c;
            visDistSq[ins] = dSq;
        }

        for (int i = 0; i < visCount; i++)
            DrawMesh(ground->chunks[visIdx[i]].mesh, ground->model.materials[0], transform);
    }
    else
    {
        DrawModel(ground->model, pos, 1.0f, WHITE);
    }

    rlActiveTextureSlot(GROUND_ROCK_NORMAL_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(GROUND_ROCK_TEXTURE_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(GROUND_ECOLOGY_DIST_TEXTURE_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(GROUND_ECOLOGY_TEXTURE_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(GROUND_RELIEF_TEXTURE_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(GROUND_DEBRIS_TEXTURE_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(GROUND_CLOUD_TEXTURE_SLOT);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    EndShaderMode();
}

void MapProp_SetGroundHabitat(MapGroundSurface *ground,
                              const Vector4 *pathSegments, int segmentCount,
                              Vector4 lakeParams)
{
    (void)ground;
    if (!pathSegments || segmentCount <= 0)
    {
        s_groundPathSegCount = 0;
        s_groundLakeParams = lakeParams;
        s_groundHabitatDirty = true;
        return;
    }
    if (segmentCount > MAX_GROUND_PATH_SEGS)
        segmentCount = MAX_GROUND_PATH_SEGS;
    s_groundPathSegCount = segmentCount;
    for (int i = 0; i < segmentCount; i++)
        s_groundPathSegs[i] = pathSegments[i];
    s_groundLakeParams = lakeParams;
    s_groundHabitatDirty = true;
}

void MapProp_DrawGroundShadowCaster(MapGroundSurface *ground, Vector3 worldCenter,
                                    Shader depthShader)
{
    if (!ground || !ground->ready || ground->model.materialCount < 1)
        return;
    Shader previous = ground->model.materials[0].shader;
    ground->model.materials[0].shader = depthShader;
    const Vector3 pos = Vector3Add(worldCenter, ground->drawOffset);
    if (ground->chunkCount > 0)
    {
        MapPropViewFrustum frustum;
        const bool cull = MapProp_BuildViewFrustum(&frustum);
        const Matrix transform = MatrixTranslate(pos.x, pos.y, pos.z);
        for (int c = 0; c < ground->chunkCount; c++)
        {
            const MapGroundChunk *chunk = &ground->chunks[c];
            if (cull)
            {
                const Vector3 wc = {chunk->center.x + pos.x, chunk->center.y + pos.y, chunk->center.z + pos.z};
                if (Ground_ShadowFrustumCullsSphere(&frustum, wc, chunk->radius))
                    continue;
            }
            DrawMesh(chunk->mesh, ground->model.materials[0], transform);
        }
    }
    else
    {
        DrawModel(ground->model, pos, 1.0f, WHITE);
    }
    rlDrawRenderBatchActive();
    ground->model.materials[0].shader = previous;
}

void MapProp_SetGroundTint(MapGroundSurface *ground, Color tint)
{
    if (!ground || !ground->ready || ground->model.materialCount < 1)
        return;
    tint.a = 255;
    ground->model.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = tint;
}

void MapProp_SetGroundSurfaceMaps(MapGroundSurface *ground,
                                  const char *grassMaterialPath,
                                  const char *soilMaterialPath)
{
    if (!ground || !ground->ready || ground->model.materialCount < 1)
        return;
    const int filterMode = Ground_GetTerrainFilterMode();
    if (grassMaterialPath)
    {
        Texture2D grassMaterial = MapLoadMippedTexture(grassMaterialPath, TEXTURE_WRAP_REPEAT);
        if (grassMaterial.id != 0)
            SetTextureFilter(grassMaterial, filterMode);
        ground->model.materials[0].maps[MATERIAL_MAP_ROUGHNESS].texture = grassMaterial;
    }
    if (soilMaterialPath)
    {
        Texture2D soilMaterial = MapLoadMippedTexture(soilMaterialPath, TEXTURE_WRAP_REPEAT);
        if (soilMaterial.id != 0)
            SetTextureFilter(soilMaterial, filterMode);
        ground->model.materials[0].maps[MATERIAL_MAP_EMISSION].texture = soilMaterial;
    }
}

void MapProp_SetGroundRockMaps(MapGroundSurface *ground,
                               const char *diffusePath,
                               const char *normalPath)
{
    if (!ground || !ground->ready)
        return;
    const int filterMode = Ground_GetTerrainFilterMode();
    ground->rockTexture = diffusePath ? MapLoadMippedTexture(diffusePath, TEXTURE_WRAP_REPEAT) : (Texture2D){0};
    ground->rockNormalTexture = normalPath ? MapLoadMippedTexture(normalPath, TEXTURE_WRAP_REPEAT) : (Texture2D){0};
    if (ground->rockTexture.id != 0)
        SetTextureFilter(ground->rockTexture, filterMode);
    if (ground->rockNormalTexture.id != 0)
        SetTextureFilter(ground->rockNormalTexture, filterMode);
}

void MapProp_UnloadGround(MapGroundSurface *ground)
{
    if (!ground)
        return;
    GroundLookup_Free(&ground->lookup);
    if (!ground->ready && ground->chunkCount <= 0 && ground->model.meshCount <= 0)
        return;
    if (ground->ecology)
        MapProp_SetGroundEcology(ground, NULL);
    // Leave ResourceManager-cached textures intact; only clear borrowed references
    ground->reliefTexture = (Texture2D){0};
    ground->debrisTexture = (Texture2D){0};
    ground->rockTexture = (Texture2D){0};
    ground->rockNormalTexture = (Texture2D){0};
    for (int c = 0; c < ground->chunkCount; c++)
        UnloadMesh(ground->chunks[c].mesh);
    ground->chunkCount = 0;
    if (ground->model.meshCount > 0 || ground->model.materialCount > 0)
        UnloadModel(ground->model);
    ground->model = (Model){0};
    ground->ready = false;
    s_groundStateShaderId = 0;
}

void MapProp_SetGroundEcology(MapGroundSurface *ground, const MapEcology *ecology)
{
    if (!ground || !ground->ready)
        return;
    ground->ecology = ecology;
}

void MapProp_SetGroundReliefMap(MapGroundSurface *ground, const char *reliefPath)
{
    if (!ground || !ground->ready)
        return;
    ground->reliefTexture = reliefPath ? MapLoadMippedTexture(reliefPath, TEXTURE_WRAP_REPEAT) : (Texture2D){0};
    if (ground->reliefTexture.id != 0)
        SetTextureFilter(ground->reliefTexture, Ground_GetTerrainFilterMode());
}

void MapProp_SetGroundDebrisMap(MapGroundSurface *ground, const char *debrisMapPath)
{
    if (!ground || !ground->ready)
        return;
    ground->debrisTexture = debrisMapPath ? MapLoadMippedTexture(debrisMapPath, TEXTURE_WRAP_REPEAT) : (Texture2D){0};
    if (ground->debrisTexture.id != 0)
        SetTextureFilter(ground->debrisTexture, Ground_GetTerrainFilterMode());
}

void MapProp_SetGroundBiomeProfile(const MapGroundBiomeProfile *profile)
{
    if (profile)
    {
        s_groundBiomeProfile = *profile;
    }
    else
    {
        s_groundBiomeProfile = (MapGroundBiomeProfile){
            .aridFactor = 0.0f,
            .strataStrength = 0.25f,
            .grusColor = {0.58f, 0.46f, 0.34f},
            .hardpanColor = {0.42f, 0.31f, 0.21f},
            .lichenColor = {0.50f, 0.40f, 0.19f},
            .volcanicFactor = 0.0f,
            .magmaGlowStrength = 0.0f,
            .ashColor = {0.16f, 0.15f, 0.16f},
            .scoriaColor = {0.34f, 0.14f, 0.10f},
            .sulfurColor = {0.62f, 0.50f, 0.16f},
            .alpineFactor = 0.0f,
            .snowSparkleStrength = 0.0f,
            .snowColor = {0.88f, 0.92f, 0.97f},
            .permafrostColor = {0.22f, 0.26f, 0.32f},
            .glacialIceColor = {0.36f, 0.72f, 0.86f},
            .metallicFactor = 0.0f,
            .oreVeinStrength = 0.0f,
            .goldVeinColor = {1.00f, 0.78f, 0.24f},
            .silverVeinColor = {0.92f, 0.95f, 0.99f},
            .ironSlateColor = {0.22f, 0.24f, 0.28f}};
    }
    s_groundBiomeDirty = true;
}

void MapProp_PrepareGroundShader(MapGroundSurface *ground)
{
    if (!ground || !ground->ready || ground->model.materialCount < 1 || !ground->model.materials)
        return;
    const int wantedMask = Ground_GetActiveBiomeMask();
    const int wantedShadow = Ground_GetActiveShadowQuality();
    if (s_groundLoadedMask == wantedMask && s_groundLoadedShadow == wantedShadow &&
        groundShader.id != 0 &&
        ground->model.materials[0].shader.id == groundShader.id)
    {
        return;
    }
    const Shader next = Ground_GetOrLoadVariant(wantedMask, wantedShadow);
    if (next.id == 0)
        return;
    s_groundLoadedMask = wantedMask;
    s_groundLoadedShadow = wantedShadow;
    Ground_BindActiveShader(next);
    ground->model.materials[0].shader = next;
    BeginShaderMode(next);
    GROUND_UPLOAD_SAMPLER_SLOTS(next);
    if (locGroundTiling >= 0)
    {
        const float tiling[2] = {ground->tiling.x, ground->tiling.y};
        SetShaderValue(next, locGroundTiling, tiling, SHADER_UNIFORM_VEC2);
    }
    EndShaderMode();
}

void MapProp_BuildGroundRimCache(MapGroundRimCache *cache, const MapGroundSurface *ground,
                                 Vector3 groundCenter, float mapWidth, float mapDepth, float cliffMinY)
{
    if (!cache) return;
    memset(cache, 0, sizeof(*cache));
    cache->mapWidth = mapWidth;
    cache->mapDepth = mapDepth;
    cache->cliffMinY = cliffMinY;
    if (!ground || !ground->ready || !ground->lookup.built || !ground->lookup.hfHeights)
        return;
    const MapGroundLookup *g = &ground->lookup;
    if (g->hfW < 2 || g->hfH < 2 ||
        !isfinite(g->hfWidth) || !isfinite(g->hfDepth) || !isfinite(g->hfTotalHeight) ||
        g->hfWidth <= 1e-6f || g->hfDepth <= 1e-6f || g->hfTotalHeight < 0.0f ||
        !isfinite(mapWidth) || !isfinite(mapDepth) || mapWidth <= 0.0f || mapDepth <= 0.0f)
        return;

    const float ox = groundCenter.x + ground->drawOffset.x;
    const float oy = groundCenter.y + ground->drawOffset.y;
    const float oz = groundCenter.z + ground->drawOffset.z;
    if (!isfinite(ox) || !isfinite(oy) || !isfinite(oz) ||
        fabsf(ox) + fabsf(oz) + fabsf(oy) + g->hfWidth + g->hfDepth + g->hfTotalHeight > 100000.0f ||
        g->hfW > 16384 || g->hfH > 16384)
        return;

    const double ixScale = (double)(g->hfW - 1) / (double)g->hfWidth;
    const double izScale = (double)(g->hfH - 1) / (double)g->hfDepth;
    const double heightScale = (double)g->hfTotalHeight / 65535.0;
    const double pad = 0.82;
    const int G = MAP_GROUND_RIM_GRID;
    for (int cz = 0; cz < G; ++cz) {
        for (int cx = 0; cx < G; ++cx) {
            const double lx = (double)mapWidth * cx / G - ox - pad;
            const double hx = (double)mapWidth * (cx + 1) / G - ox + pad;
            const double lz = (double)mapDepth * cz / G - oz - pad;
            const double hz = (double)mapDepth * (cz + 1) / G - oz + pad;
            if (lx < 0.0 || lz < 0.0 || hx > g->hfWidth || hz > g->hfDepth) continue;
            int x0 = (int)floor(lx * ixScale) - 1, x1 = (int)ceil(hx * ixScale) + 1;
            int z0 = (int)floor(lz * izScale) - 1, z1 = (int)ceil(hz * izScale) + 1;
            if (x0 < 0) x0 = 0;
            if (z0 < 0) z0 = 0;
            if (x1 >= g->hfW) x1 = g->hfW - 1;
            if (z1 >= g->hfH) z1 = g->hfH - 1;
            unsigned int lo = 65535u, hi = 0u, dx = 0u, dz = 0u;
            for (int z = z0; z <= z1; ++z) {
                const unsigned short *row = g->hfHeights + (size_t)z * (size_t)g->hfW;
                for (int x = x0; x <= x1; ++x) {
                    const unsigned int h = row[x];
                    if (h < lo) lo = h;
                    if (h > hi) hi = h;
                    if (x < x1) {
                        const unsigned int d = (unsigned int)abs((int)row[x + 1] - (int)h);
                        if (d > dx) dx = d;
                    }
                    if (z < z1) {
                        const unsigned int d = (unsigned int)abs((int)row[x + g->hfW] - (int)h);
                        if (d > dz) dz = d;
                    }
                }
            }
            const double eps = fmax(0.02, 16.0 * (double)FLT_EPSILON * ((double)g->hfTotalHeight + fabs((double)oy) + 1.0));
            const double minY = (double)lo * heightScale + oy;
            const double spanY = (double)(hi - lo) * heightScale;
            const double deltaError = 4.0 * (double)FLT_EPSILON * (double)g->hfTotalHeight;
            const double sx = ((double)dx * heightScale + deltaError) * ixScale;
            const double sz = ((double)dz * heightScale + deltaError) * izScale;
            const bool smallDrop = spanY < 0.40 - eps;
            const bool gentle = minY > -0.30 + eps && sx * sx + sz * sz < (1.0 / (0.63 * 0.63) - 1.0);
            if (minY > (double)cliffMinY + eps && (smallDrop || gentle))
                cache->safe[cz * G + cx] = 1;
        }
    }
    cache->ready = true;
}

bool MapProp_IsGroundRimSafe(const MapGroundRimCache *cache, float x, float z)
{
    if (!cache || !cache->ready ||
        !(x >= 0.0f && z >= 0.0f && x < cache->mapWidth && z < cache->mapDepth))
        return false;
    const int G = MAP_GROUND_RIM_GRID;
    const int cx = (int)((double)x * G / (double)cache->mapWidth);
    const int cz = (int)((double)z * G / (double)cache->mapDepth);
    return cx >= 0 && cx < G && cz >= 0 && cz < G && cache->safe[cz * G + cx] != 0;
}

float MapProp_EvaluateGroundRimTaper(const MapGroundRimCache *cache, const MapGroundSurface *ground,
                                     Vector3 groundCenter, float cx, float cz,
                                     float cliffMinY, float minNormalY)
{
    Vector3 pos, normal;
    if (!ground || !MapProp_SampleGroundSurface(ground, groundCenter, cx, cz, &pos, &normal))
        return 0.0f;
    if (pos.y <= cliffMinY || normal.y <= minNormalY)
        return 0.0f;

    static const float kDirX[4] = {1.0f, -1.0f, 0.0f, 0.0f};
    static const float kDirZ[4] = {0.0f, 0.0f, 1.0f, -1.0f};
    float rimTaper = 1.0f;
    const int rimDirs = MapProp_IsGroundRimSafe(cache, cx, cz) ? 0 : 4;
    for (int d = 0; d < rimDirs; ++d) {
        Vector3 pNear, nNear;
        const bool okNear = MapProp_SampleGroundSurface(ground, groundCenter,
            cx + kDirX[d] * 0.42f, cz + kDirZ[d] * 0.42f, &pNear, &nNear);
        if (!okNear || pNear.y <= cliffMinY ||
            (pos.y - pNear.y > 0.40f && (pNear.y < -0.30f || nNear.y < 0.60f)))
            return 0.0f;

        Vector3 pFar, nFar;
        const bool okFar = MapProp_SampleGroundSurface(ground, groundCenter,
            cx + kDirX[d] * 0.78f, cz + kDirZ[d] * 0.78f, &pFar, &nFar);
        if (!okFar || pFar.y <= cliffMinY ||
            (pos.y - pFar.y > 0.55f && (pFar.y < -0.35f || nFar.y < 0.62f)))
            rimTaper = 0.48f;
    }
    return rimTaper;
}
