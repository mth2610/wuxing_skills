// ============================================================================
// Bach Lau (Silky Pampas / Silvergrass) GPU Instanced Flora Pipeline
// Upgraded from Bach-Lau-Song.html:
//   - Single 12-vertex / 8-triangle ribbon template (down from 316v/192t -> 24x fewer tris)
//   - Procedural 4-variant RGBA8 mipmapped silky feather atlas (128x1024, R=shade, A=alpha,
//     G/B=fine mid-distance clump leaves) mirrored per seed for 8 distinct silhouettes
//   - Circular-arc tangent-rolled bending + shared asymmetric gust-wave LUT (u_windWaveMap)
//   - Zero-discard tapered light-facing shadow caster (8 tris vs 84 tris)
// ============================================================================

#include <limits.h>

#define CO_LAU_SILK_W 256
#define CO_LAU_SILK_H 512
#define CO_LAU_SILK_VARIANTS 4

static Mesh s_coLauMesh = {0};
static Texture2D s_coLauSilkAtlas = {0};
static bool s_coLauTemplateReady = false;
static Shader s_coLauShader = {0};
static Shader s_coLauShadowShader = {0};
static unsigned int s_coLauCachedShaderId[2] = {0, 0};
static int s_coLauInstanceTexLoc[2] = {-1, -1};
static int s_coLauLodStrideLoc[2] = {-1, -1};
static int s_coLauWorldOffsetLoc[2] = {-1, -1};
static int s_coLauWindWaveLoc[2] = {-1, -1};
static int s_coLauWindWaveEnabledLoc[2] = {-1, -1};
static int s_coLauSilkAtlasLoc = -1;
static int s_coLauShadowLightDirLoc = -1;

static inline float CoLau_Rand01(unsigned int *seed)
{
    *seed = (*seed) * 1664525u + 1013904223u;
    return (float)(*seed) * (1.0f / 4294967296.0f);
}

static inline float CoLau_Sat(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float CoLau_Smooth(float a, float b, float x)
{
    float t = CoLau_Sat((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}

static void CoLau_DrawSilkLine(unsigned char *cell, float x, float y,
                               float dx, float dy, float bend,
                               float size, float light, float opacity)
{
    int steps = (int)ceilf(1.8f * (fabsf(dx) + fabsf(dy)));
    if (steps < 1)
        steps = 1;
    const float invSteps = 1.0f / (float)steps;

    for (int i = 0; i <= steps; i++)
    {
        float t = (float)i * invSteps;
        float u = x + (dx + bend * (1.0f - t)) * t;
        float v = y + dy * t;
        if (v < 0.0f || v >= (float)CO_LAU_SILK_H)
            continue;
        float k = size * (1.0f - 0.89f * t);
        int py = (int)floorf(v) * CO_LAU_SILK_W;
        int jStart = (int)floorf(u - k - 1.0f);
        int jEnd = (int)floorf(u + k + 1.0f);
        if (jStart < 0) jStart = 0;
        if (jEnd >= CO_LAU_SILK_W) jEnd = CO_LAU_SILK_W - 1;

        for (int j = jStart; j <= jEnd; j++)
        {
            float f = CoLau_Sat(k + 0.6f - fabsf((float)j - u)) * opacity;
            if (f <= 0.0001f)
                continue;
            size_t p = (size_t)(py + j) * 4u;
            float oldA = (float)cell[p + 3] * (1.0f / 255.0f);
            float alpha = f + oldA * (1.0f - f);
            if (alpha > 0.001f)
            {
                float rNew = (light * 255.0f * f + (float)cell[p + 0] * oldA * (1.0f - f)) / alpha;
                cell[p + 0] = (unsigned char)lroundf(rNew < 0.0f ? 0.0f : (rNew > 255.0f ? 255.0f : rNew));
                cell[p + 3] = (unsigned char)lroundf(alpha * 255.0f);
            }
        }
    }
}

static bool CoLau_BuildSilkAtlas(void)
{
    const size_t cellPixels = (size_t)CO_LAU_SILK_W * (size_t)CO_LAU_SILK_H;
    const size_t cellBytes = cellPixels * 4u;
    const size_t atlasBytes = cellBytes * (size_t)CO_LAU_SILK_VARIANTS;
    unsigned char *atlas = (unsigned char *)RL_CALLOC(atlasBytes, 1);
    if (!atlas)
        return false;

    const float cx = (float)CO_LAU_SILK_W * 0.5f;
    const float maxH = (float)CO_LAU_SILK_H;

    for (int n = 0; n < CO_LAU_SILK_VARIANTS; n++)
    {
        unsigned char *cell = atlas + (size_t)n * cellBytes;
        unsigned int r = 4243u + (unsigned int)n * 339u;

        // Graceful tapered central rachis spine (bottom y=0 collar -> wispy apex y=496).
        const float spineBend = (CoLau_Rand01(&r) - 0.5f) * 14.0f;
        CoLau_DrawSilkLine(cell, cx, 0.0f, spineBend * 0.5f, maxH - 16.0f, spineBend, 3.2f, 0.44f, 0.96f);

        // Layered airy pampas/phragmites plumes constrained strictly inside a tapered flame-spindle
        // envelope (both base & tip endpoints clamped to envW so apex tapers to a delicate wispy point).
        const int branches = 76 + 10 * n;
        for (int i = 0; i < branches; i++)
        {
            const float s = (CoLau_Rand01(&r) > 0.5f) ? 1.0f : -1.0f;
            const float b = powf(CoLau_Rand01(&r), 1.08f);
            const float y0 = 14.0f + b * (maxH - 72.0f);
            const float uBase = y0 / maxH;
            const float rachisX = cx + (spineBend * 0.5f + spineBend * (1.0f - uBase)) * uBase;

            const float dy = (56.0f + 80.0f * CoLau_Rand01(&r)) * (1.0f - 0.52f * uBase);
            const float uTip = CoLau_Sat((y0 + dy) / maxH);
            const float envS0 = sinf(3.14159265f * powf(CoLau_Sat(uBase), 0.72f));
            const float envS1 = sinf(3.14159265f * powf(uTip, 0.72f));
            const float envW = 4.0f + 98.0f * powf(fmaxf(0.0f, 0.55f * envS0 + 0.45f * envS1), 0.92f)
                             * (1.0f - 0.42f * CoLau_Smooth(0.68f, 1.0f, uTip));

            const float reach = envW * (0.38f + 0.64f * CoLau_Rand01(&r));
            const float dx = s * reach;
            const float bend = dx * (0.16f + 0.34f * CoLau_Rand01(&r));
            // Luminous silky barbules: gentle recessed core -> bright silvery-ivory outer wisps.
            const float light = 0.48f + 0.34f * uBase + 0.18f * CoLau_Rand01(&r);
            CoLau_DrawSilkLine(cell, rachisX, y0, dx, dy, bend, 1.9f, light, 0.90f);

            for (int j = 0; j < 7; j++)
            {
                const float t = 0.14f + 0.70f * CoLau_Rand01(&r);
                const float bx = rachisX + (dx + bend * (1.0f - t)) * t;
                const float by = y0 + dy * t;
                const float bdx = dx * (0.16f + 0.32f * CoLau_Rand01(&r));
                const float bdy = dy * (0.28f + 0.40f * CoLau_Rand01(&r));
                const float bbend = s * (3.0f + 10.0f * CoLau_Rand01(&r));
                const float bsize = 0.70f + 0.95f * CoLau_Rand01(&r);
                const float bl = (light + 0.24f > 1.0f) ? 1.0f : (light + 0.24f);
                CoLau_DrawSilkLine(cell, bx, by, bdx, bdy, bbend, bsize, bl, 0.64f);
            }
        }

        // Bake radial translucency weight in B (0 at delicate outer wisps, 1 at inner body)
        // and fill empty transparent RGB with neutral bright ivory (245) to prevent dark mip halos.
        for (int y = 0; y < CO_LAU_SILK_H; y++)
        {
            const float fy = (float)y / maxH;
            for (int x = 0; x < CO_LAU_SILK_W; x++)
            {
                const size_t p = ((size_t)y * (size_t)CO_LAU_SILK_W + (size_t)x) * 4u;
                const float distX = fabsf((float)x - cx) / cx;
                const float coreW = CoLau_Sat(1.0f - distX * 1.45f) * (1.0f - 0.55f * fy);
                cell[p + 2] = (unsigned char)lroundf(coreW * 255.0f);
                if (cell[p + 3] == 0)
                    cell[p + 0] = 245;
            }
        }
    }

    Image img = {
        .data = atlas,
        .width = CO_LAU_SILK_W,
        .height = CO_LAU_SILK_H * CO_LAU_SILK_VARIANTS,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
    };
    s_coLauSilkAtlas = LoadTextureFromImage(img);
    RL_FREE(atlas);

    if (s_coLauSilkAtlas.id == 0)
        return false;

    GenTextureMipmaps(&s_coLauSilkAtlas);
    SetTextureFilter(s_coLauSilkAtlas, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(s_coLauSilkAtlas, TEXTURE_WRAP_CLAMP);
    return true;
}

static void CoLau_UnloadTemplate(void)
{
    if (s_coLauMesh.vaoId != 0)
    {
        UnloadMesh(s_coLauMesh);
        s_coLauMesh = (Mesh){0};
    }
    if (s_coLauSilkAtlas.id != 0)
    {
        UnloadTexture(s_coLauSilkAtlas);
        s_coLauSilkAtlas = (Texture2D){0};
    }
    s_coLauTemplateReady = false;
}

static bool CoLau_BuildTemplateMesh(Mesh *outMesh)
{
    // 6 pairs = 12 vertices, 4 quads = 8 triangles = 24 indices.
    // Rows 0..2: stem [0, 0.335, 0.60], isPlume = 0.0
    // Rows 3..5: plume [0.58, 0.80, 1.0], isPlume = 1.0 (slight 2cm overlap hides collar seam)
    static const float kRowsY[6] = {0.0f, 0.335f, 0.60f, 0.58f, 0.80f, 1.0f};
    static const float kRowsPlume[6] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    static const unsigned short kIndices[24] = {
        0, 1, 2, 2, 1, 3,
        2, 3, 4, 4, 3, 5,
        6, 7, 8, 8, 7, 9,
        8, 9, 10, 10, 9, 11,
    };

    Mesh mesh = {0};
    mesh.vertexCount = 12;
    mesh.triangleCount = 8;
    mesh.vertices = (float *)RL_MALLOC(12u * 3u * sizeof(float));
    mesh.indices = (unsigned short *)RL_MALLOC(24u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.indices)
    {
        if (mesh.vertices) RL_FREE(mesh.vertices);
        if (mesh.indices) RL_FREE(mesh.indices);
        return false;
    }

    for (int r = 0; r < 6; r++)
    {
        const int v0 = r * 2;
        mesh.vertices[v0 * 3 + 0] = -0.5f;
        mesh.vertices[v0 * 3 + 1] = kRowsY[r];
        mesh.vertices[v0 * 3 + 2] = kRowsPlume[r];

        const int v1 = v0 + 1;
        mesh.vertices[v1 * 3 + 0] = 0.5f;
        mesh.vertices[v1 * 3 + 1] = kRowsY[r];
        mesh.vertices[v1 * 3 + 2] = kRowsPlume[r];
    }
    memcpy(mesh.indices, kIndices, sizeof(kIndices));

    UploadMesh(&mesh, false);
    RL_FREE(mesh.vertices);
    RL_FREE(mesh.indices);
    mesh.vertices = NULL;
    mesh.indices = NULL;

    if (mesh.vaoId == 0)
    {
        if (mesh.vboId) UnloadMesh(mesh);
        return false;
    }
    *outMesh = mesh;
    return true;
}

static bool CoLau_BuildTemplate(void)
{
    CoLau_UnloadTemplate();
    if (!CoLau_BuildSilkAtlas())
        return false;
    if (!CoLau_BuildTemplateMesh(&s_coLauMesh))
    {
        CoLau_UnloadTemplate();
        return false;
    }
    s_coLauTemplateReady = true;
    return true;
}

static Shader CoLau_GetShader(bool shadow)
{
    Shader *shader = shadow ? &s_coLauShadowShader : &s_coLauShader;
    int pass = shadow ? 1 : 0;
    if (shader->id == 0 || s_coLauCachedShaderId[pass] != shader->id)
    {
        if (shader->id == 0)
        {
            *shader = ResourceManager_LoadShader(
                shadow ? "maps/toolkit/shaders/colau_plume_shadow.vs"
                       : "maps/toolkit/shaders/colau_plume.vs",
                shadow ? "maps/toolkit/shaders/nature_shadow.fs"
                       : "maps/toolkit/shaders/colau_plume.fs");
        }
        if (!shader->id || !shader->locs || shader->id == rlGetShaderIdDefault())
        {
            *shader = (Shader){0};
            return *shader;
        }
        if (shader->id != 0 && shader->locs != NULL)
        {
            shader->locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(*shader, "vertexPosition");
            shader->locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(*shader, "mvp");
            shader->locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*shader, "matModel");
            shader->locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(*shader, "colDiffuse");
            s_coLauInstanceTexLoc[pass] = GetShaderLocation(*shader, "u_coLauInstances");
            s_coLauLodStrideLoc[pass] = GetShaderLocation(*shader, "u_lodStride");
            s_coLauWorldOffsetLoc[pass] = GetShaderLocation(*shader, "u_worldOffset");
            s_coLauWindWaveLoc[pass] = GetShaderLocation(*shader, "u_windWaveMap");
            s_coLauWindWaveEnabledLoc[pass] = GetShaderLocation(*shader, "u_windWaveEnabled");
            if (shadow)
                s_coLauShadowLightDirLoc = GetShaderLocation(*shader, "u_lightDir");
            if (!shadow)
            {
                s_coLauSilkAtlasLoc = GetShaderLocation(*shader, "u_coLauSilkAtlas");
                MapShadow_ConfigureShader(*shader);
                VFXLight_RegisterShader(*shader);
            }
            (void)Nature_GetCachedLocs(*shader);
            s_coLauCachedShaderId[pass] = shader->id;
        }
    }
    return *shader;
}

static bool CoLau_Init(void)
{
    if (s_coLauTemplateReady)
        return true;

    Shader vis = CoLau_GetShader(false);
    Shader shd = CoLau_GetShader(true);
    if (vis.id == 0 || vis.id == rlGetShaderIdDefault() ||
        shd.id == 0 || shd.id == rlGetShaderIdDefault() ||
        s_coLauInstanceTexLoc[0] < 0)
        return false;

    return CoLau_BuildTemplate();
}

MapCoLauField MapProp_CreateCoLauField(const MapCoLauPlacement *placements, int count)
{
    MapCoLauField field = {0};
    if (!placements || count <= 0)
        return field;

    if (!CoLau_Init())
        return field;

    const int rows = 1 + (count - 1) / 256;
    const size_t rowBytes = 512u * 4u * sizeof(float);
    if ((size_t)rows > (size_t)INT_MAX / rowBytes)
        return field;
    const size_t atlasBytes = (size_t)rows * rowBytes;
    float *pixels = (float *)MemAlloc((unsigned int)atlasBytes);
    if (!pixels)
        return field;

    const size_t usedBytes = (size_t)count * 8u * sizeof(float);
    memset((unsigned char *)pixels + usedBytes, 0, atlasBytes - usedBytes);
    Vector3 boundsMin = {INFINITY, INFINITY, INFINITY};
    Vector3 boundsMax = {-INFINITY, -INFINITY, -INFINITY};

    for (int i = 0; i < count; i++)
    {
        const MapCoLauPlacement *p = &placements[i];
        if (!isfinite(p->position.x) || !isfinite(p->position.y) || !isfinite(p->position.z))
        {
            MemFree(pixels);
            return field;
        }
        float h = (isfinite(p->height) && p->height > 0.5f) ? p->height : 1.55f;
        float sc = (isfinite(p->scale) && p->scale > 0.1f) ? p->scale : 1.0f;
        const float renderedH = fmaxf(h, 0.72f);
        const float renderedSc = fmaxf(sc, 0.4f);
        const float top = renderedH * renderedSc;
        const float bendPad = renderedH * 0.55f;
        const float rPad = 0.48f * renderedSc + bendPad;
        const float bottom = 0.10f * bendPad + 0.05f * renderedSc;
        if (!isfinite(top) || !isfinite(rPad))
        {
            MemFree(pixels);
            return field;
        }

        if (p->position.x - rPad < boundsMin.x) boundsMin.x = p->position.x - rPad;
        if (p->position.y - bottom < boundsMin.y) boundsMin.y = p->position.y - bottom;
        if (p->position.z - rPad < boundsMin.z) boundsMin.z = p->position.z - rPad;
        if (p->position.x + rPad > boundsMax.x) boundsMax.x = p->position.x + rPad;
        if (p->position.y + top + 0.05f * renderedSc > boundsMax.y) boundsMax.y = p->position.y + top + 0.05f * renderedSc;
        if (p->position.z + rPad > boundsMax.z) boundsMax.z = p->position.z + rPad;

        int base = i * 8;
        Color tint = (p->tint.a > 0) ? p->tint : (Color){228, 230, 223, 255};
        int packedRGB = ((int)tint.r << 16) | ((int)tint.g << 8) | (int)tint.b;

        pixels[base + 0] = p->position.x;
        pixels[base + 1] = p->position.y;
        pixels[base + 2] = p->position.z;
        pixels[base + 3] = isfinite(p->phase) ? p->phase : 0.0f;

        pixels[base + 4] = h;
        pixels[base + 5] = sc;
        pixels[base + 6] = isfinite(p->rotationDeg) ? p->rotationDeg * DEG2RAD : 0.0f;
        pixels[base + 7] = (float)packedRGB;
    }

    const Vector3 boundsCenter = Vector3Add(Vector3Scale(boundsMin, 0.5f), Vector3Scale(boundsMax, 0.5f));
    const float boundsRadius = Vector3Distance(boundsMin, boundsMax) * 0.5f + 0.5f;
    if (!isfinite(boundsCenter.x) || !isfinite(boundsCenter.y) || !isfinite(boundsCenter.z) || !isfinite(boundsRadius))
    {
        MemFree(pixels);
        return field;
    }

    Image instImg = {
        .data = pixels,
        .width = 512,
        .height = rows,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,
    };
    field.instanceTexture = LoadTextureFromImage(instImg);
    MemFree(pixels);

    if (field.instanceTexture.id != 0)
    {
        SetTextureFilter(field.instanceTexture, TEXTURE_FILTER_POINT);
        SetTextureWrap(field.instanceTexture, TEXTURE_WRAP_CLAMP);
        field.instanceCount = count;
        field.boundsCenter = boundsCenter;
        field.boundsRadius = boundsRadius;
        field.drawDistance = 88.0f;
        field.lodDistance = 36.0f;
        field.shadowDistance = 28.0f;
        field.ready = true;
    }
    return field;
}

static void CoLau_SortFieldsFrontToBack(int *order, float *depth, int count)
{
    if (count <= 1)
        return;
    if (count <= 24)
    {
        for (int i = 1; i < count; i++)
        {
            int keyIdx = order[i];
            float keyDepth = depth[i];
            int j = i - 1;
            while (j >= 0 && depth[j] > keyDepth)
            {
                order[j + 1] = order[j];
                depth[j + 1] = depth[j];
                j--;
            }
            order[j + 1] = keyIdx;
            depth[j + 1] = keyDepth;
        }
        return;
    }
    static const int gaps[5] = {57, 23, 10, 4, 1};
    for (int g = 0; g < 5; g++)
    {
        int gap = gaps[g];
        for (int i = gap; i < count; i++)
        {
            int keyIdx = order[i];
            float keyDepth = depth[i];
            int j = i;
            while (j >= gap && depth[j - gap] > keyDepth)
            {
                order[j] = order[j - gap];
                depth[j] = depth[j - gap];
                j -= gap;
            }
            order[j] = keyIdx;
            depth[j] = keyDepth;
        }
    }
}

static void CoLau_BindWaveSampler(Shader shader, int waveLoc, int waveEnabledLoc)
{
    Texture2D waveTex = Nature_GetWindWaveTexture();
    int waveEn = (waveTex.id != 0) ? 1 : 0;
    if (waveEnabledLoc >= 0)
        SetShaderValue(shader, waveEnabledLoc, &waveEn, SHADER_UNIFORM_INT);
    if (waveLoc >= 0)
    {
        int u7 = 7;
        rlActiveTextureSlot(u7);
        rlEnableTexture(waveTex.id ? waveTex.id : rlGetTextureIdDefault());
        SetShaderValue(shader, waveLoc, &u7, SHADER_UNIFORM_INT);
    }
}

void MapProp_DrawCoLauFieldBatch(MapCoLauField *fields, int fieldCount, Vector3 worldOffset,
                                 float time, Vector2 windDirection, float windStrength)
{
    if (!fields || fieldCount <= 0 || !s_coLauTemplateReady)
        return;

    Nature_RefreshFrustumCache();

    GfxQuality quality = GfxQuality_Get();
    float rangeScale = (quality >= GFX_HIGH) ? 1.0f
                                             : (quality == GFX_MED ? 0.84f : 0.68f);

    static int *s_coLauOrder = NULL;
    static float *s_coLauDepth = NULL;
    static int s_coLauCapacity = 0;

    int localOrder[128];
    float localDepth[128];
    int *drawOrder = localOrder;
    float *drawDepth = localDepth;

    if (fieldCount > 128)
    {
        if (fieldCount > s_coLauCapacity)
        {
            if ((size_t)fieldCount > (size_t)INT_MAX / sizeof(float) ||
                (size_t)fieldCount > (size_t)INT_MAX / sizeof(int))
                return;
            int *grownOrder = (int *)RL_REALLOC(s_coLauOrder, (size_t)fieldCount * sizeof(int));
            if (!grownOrder) return;
            s_coLauOrder = grownOrder;
            float *grownDepth = (float *)RL_REALLOC(s_coLauDepth, (size_t)fieldCount * sizeof(float));
            if (!grownDepth) return;
            s_coLauDepth = grownDepth;
            s_coLauCapacity = fieldCount;
        }
        drawOrder = s_coLauOrder;
        drawDepth = s_coLauDepth;
    }

    int drawCount = 0;
    Vector3 camPos = camera.position;
    for (int i = 0; i < fieldCount; i++)
    {
        MapCoLauField *field = &fields[i];
        if (!field->ready || field->instanceCount <= 0)
            continue;

        Vector3 center = Vector3Add(field->boundsCenter, worldOffset);
        float dx = camPos.x - center.x;
        float dy = camPos.y - center.y;
        float dz = camPos.z - center.z;
        float distSq = dx * dx + dy * dy + dz * dz;
        float maxDraw = field->drawDistance * rangeScale + field->boundsRadius;
        if (distSq > maxDraw * maxDraw)
            continue;

        if (!Nature_IsChunkVisibleFast(center, field->boundsRadius))
            continue;

        drawOrder[drawCount] = i;
        drawDepth[drawCount] = distSq;
        drawCount++;
    }

    if (drawCount <= 0)
        return;

    Shader shader = CoLau_GetShader(false);
    if (shader.id == 0 || shader.id == rlGetShaderIdDefault() || !shader.locs)
        return;

    if (s_velCoLauCount < NATURE_VEL_MAX_COLAU)
    {
        s_velCoLauQueue[s_velCoLauCount++] = (NatureVelCoLauEntry){
            .fields = fields,
            .fieldCount = fieldCount,
            .worldOffset = worldOffset,
            .time = time,
            .prevTime = Nature_ResolveVelPrevTime(fields, time),
            .windDirection = windDirection,
            .windStrength = windStrength,
        };
    }

    if (drawCount > 1)
        CoLau_SortFieldsFrontToBack(drawOrder, drawDepth, drawCount);

    Nature_BeginInstanceReceiver(shader);
    Nature_UpdateShader(shader, time, windDirection, windStrength,
                        false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    rlDisableBackfaceCulling();

    Matrix model = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);
    model = MatrixMultiply(model, rlGetMatrixTransform());
    Matrix mvp = MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection());
    SetShaderValueMatrix(shader, shader.locs[SHADER_LOC_MATRIX_MVP], mvp);

    if (s_coLauWorldOffsetLoc[0] >= 0)
        SetShaderValue(shader, s_coLauWorldOffsetLoc[0], &worldOffset, SHADER_UNIFORM_VEC3);
    if (s_coLauInstanceTexLoc[0] >= 0)
    {
        int unit0 = 0;
        SetShaderValue(shader, s_coLauInstanceTexLoc[0], &unit0, SHADER_UNIFORM_INT);
    }
    if (s_coLauSilkAtlasLoc >= 0)
    {
        int u6 = 6;
        rlActiveTextureSlot(u6);
        rlEnableTexture(s_coLauSilkAtlas.id ? s_coLauSilkAtlas.id : rlGetTextureIdDefault());
        SetShaderValue(shader, s_coLauSilkAtlasLoc, &u6, SHADER_UNIFORM_INT);
    }
    CoLau_BindWaveSampler(shader, s_coLauWindWaveLoc[0], s_coLauWindWaveEnabledLoc[0]);

    rlEnableVertexArray(s_coLauMesh.vaoId);
    unsigned int activeTexId = 0;
    int activeStride = -1;

    for (int d = 0; d < drawCount; d++)
    {
        int i = drawOrder[d];
        MapCoLauField *field = &fields[i];
        float distSq = drawDepth[d];
        float lodDist = field->lodDistance + field->boundsRadius;
        int stride = (quality == GFX_LOW && distSq > (lodDist * 1.6f) * (lodDist * 1.6f)) ? 2 : 1;
        int instances = (stride > 1) ? (1 + (field->instanceCount - 1) / stride) : field->instanceCount;
        if (instances <= 0)
            continue;

        if (activeStride != stride && s_coLauLodStrideLoc[0] >= 0)
        {
            SetShaderValue(shader, s_coLauLodStrideLoc[0], &stride, SHADER_UNIFORM_INT);
            activeStride = stride;
        }
        if (activeTexId != field->instanceTexture.id)
        {
            rlActiveTextureSlot(0);
            rlEnableTexture(field->instanceTexture.id);
            activeTexId = field->instanceTexture.id;
        }
        rlDrawVertexArrayElementsInstanced(0, s_coLauMesh.triangleCount * 3, NULL, instances);
    }

    rlDisableVertexArray();
    rlActiveTextureSlot(7);
    rlDisableTexture();
    rlActiveTextureSlot(6);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    rlDisableTexture();
    Nature_EndWindReceiverShader();
    rlEnableBackfaceCulling();
}

void MapProp_DrawCoLauField(MapCoLauField *field, Vector3 worldOffset,
                            float time, Vector2 windDirection, float windStrength)
{
    MapProp_DrawCoLauFieldBatch(field, 1, worldOffset, time, windDirection, windStrength);
}

static Shader s_coLauVelShader = {0};
static unsigned int s_coLauVelShaderId = 0;
static int s_coLauVelInstLoc = -1, s_coLauVelStrideLoc = -1, s_coLauVelOffsetLoc = -1;
static int s_coLauVelCurrVpLoc = -1, s_coLauVelPrevVpLoc = -1, s_coLauVelPrevTimeLoc = -1;
static int s_coLauVelPrevInterMapLoc = -1, s_coLauVelPrevInterCenterLoc = -1, s_coLauVelPrevInterEnLoc = -1;
static int s_coLauVelSilkLoc = -1, s_coLauVelWaveLoc = -1, s_coLauVelWaveEnLoc = -1;

static Shader CoLau_GetVelShader(void)
{
    if (s_coLauVelShader.id == 0 || s_coLauVelShaderId != s_coLauVelShader.id)
    {
        if (s_coLauVelShader.id == 0)
            s_coLauVelShader = ResourceManager_LoadShader("maps/toolkit/shaders/colau_velocity.vs",
                                                          "maps/toolkit/shaders/colau_velocity.fs");
        if (s_coLauVelShader.id == 0 || s_coLauVelShader.id == rlGetShaderIdDefault() || !s_coLauVelShader.locs)
        {
            s_coLauVelShader = (Shader){0};
            return s_coLauVelShader;
        }
        s_coLauVelInstLoc = GetShaderLocation(s_coLauVelShader, "u_coLauInstances");
        s_coLauVelStrideLoc = GetShaderLocation(s_coLauVelShader, "u_lodStride");
        s_coLauVelOffsetLoc = GetShaderLocation(s_coLauVelShader, "u_worldOffset");
        s_coLauVelCurrVpLoc = GetShaderLocation(s_coLauVelShader, "u_currViewProjNoJitter");
        s_coLauVelPrevVpLoc = GetShaderLocation(s_coLauVelShader, "u_prevViewProjNoJitter");
        s_coLauVelPrevTimeLoc = GetShaderLocation(s_coLauVelShader, "u_prevTime");
        s_coLauVelPrevInterMapLoc = GetShaderLocation(s_coLauVelShader, "u_prevInteractionMap");
        s_coLauVelPrevInterCenterLoc = GetShaderLocation(s_coLauVelShader, "u_prevInteractionCenter");
        s_coLauVelPrevInterEnLoc = GetShaderLocation(s_coLauVelShader, "u_prevInteractionEnabled");
        s_coLauVelSilkLoc = GetShaderLocation(s_coLauVelShader, "u_coLauSilkAtlas");
        s_coLauVelWaveLoc = GetShaderLocation(s_coLauVelShader, "u_windWaveMap");
        s_coLauVelWaveEnLoc = GetShaderLocation(s_coLauVelShader, "u_windWaveEnabled");
        s_coLauVelShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s_coLauVelShader, "mvp");
        (void)Nature_GetCachedLocs(s_coLauVelShader);
        s_coLauVelShaderId = s_coLauVelShader.id;
    }
    return s_coLauVelShader;
}

static void CoLau_DrawVelocity(const NatureVelCoLauEntry *entry, Matrix currVP, Matrix prevVP)
{
    if (!entry || !entry->fields || entry->fieldCount <= 0 || !s_coLauTemplateReady)
        return;
    Shader shader = CoLau_GetVelShader();
    if (shader.id == 0 || shader.id == rlGetShaderIdDefault() || !shader.locs)
        return;

    Nature_RefreshFrustumCache();
    GfxQuality quality = GfxQuality_Get();
    float rangeScale = (quality >= GFX_HIGH) ? 1.0f : (quality == GFX_MED ? 0.84f : 0.68f);
    Vector3 camPos = camera.position;

    Nature_BeginInstanceReceiver(shader);
    Nature_UpdateShader(shader, entry->time, entry->windDirection, entry->windStrength,
                        false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
    if (s_coLauVelCurrVpLoc >= 0) SetShaderValueMatrix(shader, s_coLauVelCurrVpLoc, currVP);
    if (s_coLauVelPrevVpLoc >= 0) SetShaderValueMatrix(shader, s_coLauVelPrevVpLoc, prevVP);
    if (s_coLauVelPrevTimeLoc >= 0) SetShaderValue(shader, s_coLauVelPrevTimeLoc, &entry->prevTime, SHADER_UNIFORM_FLOAT);
    int prevEn = s_naturePrevInteractionReady ? 1 : 0;
    if (s_coLauVelPrevInterEnLoc >= 0) SetShaderValue(shader, s_coLauVelPrevInterEnLoc, &prevEn, SHADER_UNIFORM_INT);
    if (s_coLauVelPrevInterCenterLoc >= 0)
        SetShaderValue(shader, s_coLauVelPrevInterCenterLoc, &s_naturePrevInteractionCenter, SHADER_UNIFORM_VEC2);
    if (s_coLauVelPrevInterMapLoc >= 0)
    {
        int u3 = 3;
        rlActiveTextureSlot(u3);
        rlEnableTexture(s_naturePrevInteractionReady ? Nature_PreviousInteractionId() : rlGetTextureIdDefault());
        SetShaderValue(shader, s_coLauVelPrevInterMapLoc, &u3, SHADER_UNIFORM_INT);
    }
    if (s_coLauVelSilkLoc >= 0)
    {
        int u6 = 6;
        rlActiveTextureSlot(u6);
        rlEnableTexture(s_coLauSilkAtlas.id ? s_coLauSilkAtlas.id : rlGetTextureIdDefault());
        SetShaderValue(shader, s_coLauVelSilkLoc, &u6, SHADER_UNIFORM_INT);
    }
    CoLau_BindWaveSampler(shader, s_coLauVelWaveLoc, s_coLauVelWaveEnLoc);

    rlDisableBackfaceCulling();
    Matrix model = MatrixTranslate(entry->worldOffset.x, entry->worldOffset.y, entry->worldOffset.z);
    model = MatrixMultiply(model, rlGetMatrixTransform());
    Matrix mvp = MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection());
    SetShaderValueMatrix(shader, shader.locs[SHADER_LOC_MATRIX_MVP], mvp);
    if (s_coLauVelOffsetLoc >= 0) SetShaderValue(shader, s_coLauVelOffsetLoc, &entry->worldOffset, SHADER_UNIFORM_VEC3);
    if (s_coLauVelInstLoc >= 0)
    {
        int u0 = 0;
        SetShaderValue(shader, s_coLauVelInstLoc, &u0, SHADER_UNIFORM_INT);
    }

    rlEnableVertexArray(s_coLauMesh.vaoId);
    unsigned int activeTex = 0;
    int activeStride = -1;
    for (int i = 0; i < entry->fieldCount; ++i)
    {
        MapCoLauField *field = &entry->fields[i];
        if (!field->ready || field->instanceCount <= 0) continue;
        Vector3 center = Vector3Add(field->boundsCenter, entry->worldOffset);
        Vector3 d = Vector3Subtract(camPos, center);
        float distSq = d.x * d.x + d.y * d.y + d.z * d.z;
        float maxDraw = field->drawDistance * rangeScale + field->boundsRadius;
        if (distSq > maxDraw * maxDraw) continue;
        if (!Nature_IsChunkVisibleFast(center, field->boundsRadius)) continue;
        float lodDist = field->lodDistance + field->boundsRadius;
        int stride = (quality == GFX_LOW && distSq > (lodDist * 1.6f) * (lodDist * 1.6f)) ? 2 : 1;
        int instances = (stride > 1) ? (1 + (field->instanceCount - 1) / stride) : field->instanceCount;
        if (instances <= 0) continue;
        if (activeStride != stride && s_coLauVelStrideLoc >= 0)
        {
            SetShaderValue(shader, s_coLauVelStrideLoc, &stride, SHADER_UNIFORM_INT);
            activeStride = stride;
        }
        if (activeTex != field->instanceTexture.id)
        {
            rlActiveTextureSlot(0);
            rlEnableTexture(field->instanceTexture.id);
            activeTex = field->instanceTexture.id;
        }
        rlDrawVertexArrayElementsInstanced(0, s_coLauMesh.triangleCount * 3, NULL, instances);
    }
    rlDisableVertexArray();
    rlActiveTextureSlot(7);
    rlDisableTexture();
    rlActiveTextureSlot(6);
    rlDisableTexture();
    rlActiveTextureSlot(3);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    rlDisableTexture();
    Nature_EndWindReceiverShader();
    rlEnableBackfaceCulling();
}

void MapProp_DrawCoLauFieldShadowCasterBatch(MapCoLauField *fields, int fieldCount, Vector3 worldOffset,
                                             float time, Vector2 windDirection, float windStrength)
{
    GfxQuality quality = GfxQuality_Get();
#ifdef __ANDROID__
    const GfxQuality minShadowTier = GFX_HIGH;
#else
    const GfxQuality minShadowTier = GFX_MED;
#endif
    if (!fields || fieldCount <= 0 || !s_coLauTemplateReady ||
        quality < minShadowTier ||
        Nature_GetShadowMode() == NATURE_SHADOW_PROJECTED_ONLY ||
        !Nature_ShadowCasterTypeEnabled(false))
        return;

    Vector3 sunDir = Nature_FastNormalize(Environment_GetSunDirection());
    if (fabsf(sunDir.y) > 0.98f)
        return;

    Shader shd = CoLau_GetShader(true);
    if (shd.id == 0 || shd.id == rlGetShaderIdDefault() || !shd.locs)
        return;

    const bool legacy = Nature_UseLegacyCasterPath();
    const bool filterActive = Nature_ShadowCasterFilterActive();
    if (legacy && !filterActive)
        Nature_RefreshFrustumCache();
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    const MapPropViewFrustum lightFrustum = (legacy || filterActive) ? (MapPropViewFrustum){0}
        : Nature_CasterFrustum(lightVP);
    Vector3 shadowFocus = {0};
    float halfExtent = 0.0f;
    EnvShadow_GetActiveCaptureBounds(&shadowFocus, &halfExtent);
    float groundRadius = fmaxf(halfExtent, 8.0f) / fmaxf(fabsf(sunDir.y), 0.32f);
    float qualityDistScale = (quality >= GFX_HIGH) ? 1.0f : 0.65f;
    Vector3 shadowSweepOffset = {sunDir.x * 1.8f, 0.0f, sunDir.z * 1.8f};
    int stride = (quality >= GFX_HIGH) ? 1 : 2;

    bool bound = false;
    unsigned int activeTexId = 0;

    for (int i = 0; i < fieldCount; i++)
    {
        MapCoLauField *field = &fields[i];
        if (!field->ready || field->instanceCount <= 0)
            continue;

        Vector3 center = Vector3Add(field->boundsCenter, worldOffset);
        if (!filterActive)
        {
            float dx = center.x - shadowFocus.x;
            float dz = center.z - shadowFocus.z;
            float distSq = dx * dx + dz * dz;
            if (field->shadowDistance > 0.0f)
            {
                float maxDist = field->shadowDistance * qualityDistScale + field->boundsRadius + 2.0f;
                if (distSq > maxDist * maxDist)
                    continue;
            }
            float covLimit = groundRadius + field->boundsRadius * 1.12f + 2.0f;
            if (distSq > covLimit * covLimit)
                continue;
            if (legacy)
            {
                const Vector3 sweptCenter = Vector3Add(center, shadowSweepOffset);
                if (!Nature_IsChunkVisibleFast(sweptCenter, field->boundsRadius + 4.0f))
                    continue;
            }
            else if (MapProp_FrustumCullsSphere(&lightFrustum, center, field->boundsRadius))
                continue;
        }

        if (!bound)
        {
            Nature_BeginInstanceReceiver(shd);
            Nature_UpdateShadowShader(shd, time, windDirection, windStrength,
                                      false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
            if (s_coLauShadowLightDirLoc >= 0)
            {
                const Vector3 lightDir = Vector3Negate(sunDir);
                SetShaderValue(shd, s_coLauShadowLightDirLoc, &lightDir, SHADER_UNIFORM_VEC3);
            }

            Matrix model = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);
            Matrix mvp = MatrixMultiply(model, lightVP);
            SetShaderValueMatrix(shd, shd.locs[SHADER_LOC_MATRIX_MVP], mvp);

            if (s_coLauWorldOffsetLoc[1] >= 0)
                SetShaderValue(shd, s_coLauWorldOffsetLoc[1], &worldOffset, SHADER_UNIFORM_VEC3);
            if (s_coLauInstanceTexLoc[1] >= 0)
            {
                int unit0 = 0;
                SetShaderValue(shd, s_coLauInstanceTexLoc[1], &unit0, SHADER_UNIFORM_INT);
            }
            if (s_coLauLodStrideLoc[1] >= 0)
                SetShaderValue(shd, s_coLauLodStrideLoc[1], &stride, SHADER_UNIFORM_INT);
            CoLau_BindWaveSampler(shd, s_coLauWindWaveLoc[1], s_coLauWindWaveEnabledLoc[1]);

            rlDisableBackfaceCulling();
            rlEnableVertexArray(s_coLauMesh.vaoId);
            bound = true;
        }

        int instances = (stride > 1) ? (1 + (field->instanceCount - 1) / stride) : field->instanceCount;
        if (instances <= 0)
            continue;

        if (activeTexId != field->instanceTexture.id)
        {
            rlActiveTextureSlot(0);
            rlEnableTexture(field->instanceTexture.id);
            activeTexId = field->instanceTexture.id;
        }
        rlDrawVertexArrayElementsInstanced(0, s_coLauMesh.triangleCount * 3, NULL, instances);
    }

    if (bound)
    {
        rlDisableVertexArray();
        rlActiveTextureSlot(7);
        rlDisableTexture();
        rlActiveTextureSlot(0);
        rlDisableTexture();
        Nature_EndWindReceiverShader();
        rlEnableBackfaceCulling();
    }
}

void MapProp_DrawCoLauFieldShadowCaster(MapCoLauField *field, Vector3 worldOffset,
                                        float time, Vector2 windDirection, float windStrength)
{
    MapProp_DrawCoLauFieldShadowCasterBatch(field, 1, worldOffset, time, windDirection, windStrength);
}

void MapProp_UnloadCoLauField(MapCoLauField *field)
{
    if (!field || !field->ready)
        return;

    // A queued batch borrows its entire contiguous field array.
    Nature_ForgetVelTime(field);
    int kept = 0;
    for (int i = 0; i < s_velCoLauCount; ++i)
    {
        const NatureVelCoLauEntry entry = s_velCoLauQueue[i];
        const uintptr_t base = (uintptr_t)entry.fields;
        if ((uintptr_t)field >= base &&
            ((uintptr_t)field - base) / sizeof(*field) < (size_t)entry.fieldCount)
            continue;
        s_velCoLauQueue[kept++] = entry;
    }
    s_velCoLauCount = kept;
    if (field->instanceTexture.id != 0)
    {
        UnloadTexture(field->instanceTexture);
        field->instanceTexture = (Texture2D){0};
    }

    field->instanceCount = 0;
    field->boundsRadius = 0.0f;
    field->ready = false;
}
