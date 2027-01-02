// Flower Field System (Optimized 3D Diamond-Cupped Petals, Analytical Vein/SSS UVs,
// 3D Far-LOD Blossoms, Front-to-Back Early-Z Batching, and Batched Shadow Casters).
// Split from map_props_nature.inl for clean modular domain separation.

#include <limits.h>

static int s_flowerSpeciesOverride = -2; // -2 = uninitialized, -1 = Mixed, 0..12 = Single species
static bool s_flowerEnvInit = false;
static bool s_flowerRendererLegacy = false;
static int s_flowerParametricEnvMode = -1; // -1 = auto, 0 = off, 1 = force on

static void Nature_InitFlowerEnvFlags(void)
{
    if (s_flowerEnvInit)
        return;
    s_flowerEnvInit = true;

    const char *renderer = getenv("WUXING_FLOWER_RENDERER");
    s_flowerRendererLegacy = (renderer != NULL && strcmp(renderer, "legacy") == 0);

    const char *envParam = getenv("WUXING_FLOWER_PARAMETRIC");
    if (envParam != NULL && (strcmp(envParam, "0") == 0 || strcmp(envParam, "false") == 0))
        s_flowerParametricEnvMode = 0;
    else if (envParam != NULL && (strcmp(envParam, "1") == 0 || strcmp(envParam, "true") == 0))
        s_flowerParametricEnvMode = 1;
    else
        s_flowerParametricEnvMode = -1;
}

static void Nature_InitFlowerSpeciesOverride(void)
{
    if (s_flowerSpeciesOverride != -2)
        return;
    const char *envSp = getenv("WUXING_FLOWER_SPECIES");
    if (envSp != NULL && envSp[0] != '\0')
    {
        char *endPtr = NULL;
        long parsed = strtol(envSp, &endPtr, 10);
        if (endPtr != envSp && parsed >= 0 && parsed <= 12)
        {
            s_flowerSpeciesOverride = (int)parsed;
            return;
        }
    }
    s_flowerSpeciesOverride = -1;
}

void MapProp_SetFlowerSpeciesOverride(int speciesVariant)
{
    if (speciesVariant < 0)
        s_flowerSpeciesOverride = -1;
    else
        s_flowerSpeciesOverride = (speciesVariant <= 12) ? speciesVariant : (speciesVariant & 7);
}

int MapProp_GetFlowerSpeciesOverride(void)
{
    Nature_InitFlowerSpeciesOverride();
    return s_flowerSpeciesOverride;
}

static inline int Nature_ResolveFlowerVariant(const MapFlowerPlacement *flower)
{
    if (s_flowerSpeciesOverride == -2)
        Nature_InitFlowerSpeciesOverride();
    if (s_flowerSpeciesOverride >= 0)
        return (s_flowerSpeciesOverride <= 12) ? s_flowerSpeciesOverride : (s_flowerSpeciesOverride & 7);
    const int v = (int)flower->bloomVariant;
    return (v >= 0 && v <= 12) ? v : (v & 7);
}

static inline Color Nature_ResolveFlowerPetalColor(const MapFlowerPlacement *flower, int resolvedVariant)
{
    if (s_flowerSpeciesOverride == -2)
        Nature_InitFlowerSpeciesOverride();
    if (s_flowerSpeciesOverride >= 0)
        return MapProp_GetFlowerSpeciesColor(resolvedVariant, flower->phase > 0.72f);
    return flower->petalColor;
}

// ============================================================================
// GPU-INSTANCED PARAMETRIC FLOWER PIPELINE ("Bách Hoa Cốc" 3-LOD Architecture)
// ============================================================================
#define FLOWER_PARAMETRIC_LODS 3
// Stem, two leaves and two rings of six petals. Each petal has a base,
// two rows of three vertices, and a tip. Eight triangles per petal.
#define FLOWER_TEMPLATE_MAX_VERTS (5 + 2 * 4 + 12 * 8)
#define FLOWER_TEMPLATE_MAX_INDICES (9 + 2 * 6 + 12 * 24)

typedef struct
{
    unsigned int vao, vertices, indices;
    int vertexCount, indexCount;
} FlowerParametricTemplate;

static FlowerParametricTemplate s_flowerTemplates[FLOWER_PARAMETRIC_LODS] = {0};
static bool s_flowerTemplatesReady = false;
// Slots: 0 = visible full, 1 = visible without VFX lights, 2 = solid shadow caster.
static Shader s_flowerParametricShaders[3] = {0};
static unsigned int s_flowerCachedShaderId[3] = {0, 0, 0};
static int s_flowerInstanceTexLoc[3] = {-1, -1, -1};
static int s_flowerSpeciesOverrideLoc[3] = {-1, -1, -1};
static int s_flowerLodStrideLoc[3] = {-1, -1, -1};
static int s_flowerWorldOffsetLoc[3] = {-1, -1, -1};
static int s_flowerBaseOffsetLoc[3] = {-1, -1, -1};

static Shader FlowerParametric_GetShaderEx(bool shadow, bool noVfx, int *outSlot)
{
    const int slot = shadow ? 2 : (noVfx ? 1 : 0);
    Shader *shader = &s_flowerParametricShaders[slot];
    static uintptr_t locsKey[3] = {0};
    const char *defines = shadow ? "#define NATURE_SHADOW_SOLID 1\n"
                                 : (noVfx ? "#define NATURE_NO_VFX_LIGHTS 1\n" : NULL);
    *shader = ResourceManager_LoadShaderVariant(
        shadow ? "maps/toolkit/shaders/flower_parametric_shadow.vs"
               : "maps/toolkit/shaders/flower_parametric.vs",
        shadow ? "maps/toolkit/shaders/nature_shadow.fs"
               : "maps/toolkit/shaders/flower_parametric.fs",
        defines);
    if (shader->id != 0 && shader->id != rlGetShaderIdDefault() &&
        shader->locs != NULL && (s_flowerCachedShaderId[slot] != shader->id ||
        locsKey[slot] != (uintptr_t)shader->locs))
    {
        shader->locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(*shader, "vertexPosition");
        shader->locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(*shader, "mvp");
        shader->locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*shader, "matModel");
        shader->locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(*shader, "colDiffuse");
        s_flowerInstanceTexLoc[slot] = GetShaderLocation(*shader, "u_flowerInstances");
        s_flowerSpeciesOverrideLoc[slot] = GetShaderLocation(*shader, "u_speciesOverride");
        s_flowerLodStrideLoc[slot] = GetShaderLocation(*shader, "u_lodStride");
        s_flowerWorldOffsetLoc[slot] = GetShaderLocation(*shader, "u_worldOffset");
        s_flowerBaseOffsetLoc[slot] = GetShaderLocation(*shader, "u_instanceBaseOffset");
        if (!shadow)
        {
            MapShadow_ConfigureShader(*shader);
            if (!noVfx) VFXLight_RegisterShader(*shader);
        }
        (void)Nature_GetCachedLocs(*shader);
        s_flowerCachedShaderId[slot] = shader->id;
        locsKey[slot] = (uintptr_t)shader->locs;
    }
    if (outSlot) *outSlot = slot;
    return *shader;
}

static Shader FlowerParametric_GetShader(bool shadow)
{
    return FlowerParametric_GetShaderEx(shadow, false, NULL);
}

static void FlowerParametric_UnloadTemplate(FlowerParametricTemplate *tmpl)
{
    if (!tmpl)
        return;
    if (tmpl->vao)
        rlUnloadVertexArray(tmpl->vao);
    if (tmpl->vertices)
        rlUnloadVertexBuffer(tmpl->vertices);
    if (tmpl->indices)
        rlUnloadVertexBuffer(tmpl->indices);
    *tmpl = (FlowerParametricTemplate){0};
}

static bool FlowerParametric_BuildTemplate(FlowerParametricTemplate *tmpl, int lod)
{
    FlowerParametric_UnloadTemplate(tmpl);

    Vector3 verts[FLOWER_TEMPLATE_MAX_VERTS];
    unsigned short indices[FLOWER_TEMPLATE_MAX_INDICES];
    int vCount = 0, iCount = 0;

    // 0. Stem (part = 0): 2 segments for LOD0, 1 segment for LOD1/LOD2
    const float tagStem = 0.0f;
    if (lod == 0)
    {
        const unsigned short b = (unsigned short)vCount;
        verts[vCount++] = (Vector3){tagStem, 0.0f, 0.0f};
        verts[vCount++] = (Vector3){tagStem, 1.0f, 0.0f};
        verts[vCount++] = (Vector3){tagStem, 0.0f, 0.5f};
        verts[vCount++] = (Vector3){tagStem, 1.0f, 0.5f};
        verts[vCount++] = (Vector3){tagStem, 0.5f, 1.0f};
        indices[iCount++] = (unsigned short)(b + 0);
        indices[iCount++] = (unsigned short)(b + 1);
        indices[iCount++] = (unsigned short)(b + 2);
        indices[iCount++] = (unsigned short)(b + 1);
        indices[iCount++] = (unsigned short)(b + 3);
        indices[iCount++] = (unsigned short)(b + 2);
        indices[iCount++] = (unsigned short)(b + 2);
        indices[iCount++] = (unsigned short)(b + 3);
        indices[iCount++] = (unsigned short)(b + 4);
    }
    else
    {
        const unsigned short b = (unsigned short)vCount;
        verts[vCount++] = (Vector3){tagStem, 0.0f, 0.0f};
        verts[vCount++] = (Vector3){tagStem, 1.0f, 0.0f};
        verts[vCount++] = (Vector3){tagStem, 0.5f, 1.0f};
        indices[iCount++] = (unsigned short)(b + 0);
        indices[iCount++] = (unsigned short)(b + 1);
        indices[iCount++] = (unsigned short)(b + 2);
    }

    // 1. Basal Sword Leaves (part = 1): 2 diamond leaves on LOD0
    if (lod == 0)
    {
        for (int l = 0; l < 2; l++)
        {
            const float tagLeaf = (float)(1 * 16 + l);
            const unsigned short b = (unsigned short)vCount;
            verts[vCount++] = (Vector3){tagLeaf, 0.5f, 0.0f};
            verts[vCount++] = (Vector3){tagLeaf, 1.0f, 0.38f};
            verts[vCount++] = (Vector3){tagLeaf, 0.5f, 1.0f};
            verts[vCount++] = (Vector3){tagLeaf, 0.0f, 0.38f};
            indices[iCount++] = (unsigned short)(b + 0);
            indices[iCount++] = (unsigned short)(b + 1);
            indices[iCount++] = (unsigned short)(b + 2);
            indices[iCount++] = (unsigned short)(b + 0);
            indices[iCount++] = (unsigned short)(b + 2);
            indices[iCount++] = (unsigned short)(b + 3);
        }
    }

    // Part 4 is the distant four-petal ring. All lower-detail rings
    // cover a full turn even when the template omits alternating petals.
    for (int ring = 0; ring < 2; ++ring)
    {
        const int petals = ring == 0 ? (lod == 2 ? 4 : 6) : (lod == 0 ? 6 : (lod == 1 ? 3 : 0));
        for (int p = 0; p < petals; ++p)
        {
            const int part = lod == 2 ? 4 : (2 + ring);
            const float tag = (float)(part * 16 + (petals == 3 ? p * 2 : p));
            const unsigned short b = (unsigned short)vCount;
            verts[vCount++] = (Vector3){tag, 0.5f, 0.0f};
            if (lod == 0)
            {
                for (int r = 0; r < 2; ++r)
                    for (int col = 0; col < 3; ++col)
                        verts[vCount++] = (Vector3){tag, col * 0.5f, r == 0 ? 0.32f : 0.72f};
                verts[vCount++] = (Vector3){tag, 0.5f, 1.0f};
                static const unsigned char triangles[] = {
                    0,1,2, 0,2,3, 1,4,2, 2,4,5, 2,5,3, 3,5,6, 4,7,5, 5,7,6
                };
                for (size_t j = 0; j < sizeof(triangles); ++j)
                    indices[iCount++] = (unsigned short)(b + triangles[j]);
            }
            else
            {
                verts[vCount++] = (Vector3){tag, 1.0f, 0.68f};
                verts[vCount++] = (Vector3){tag, 0.0f, 0.68f};
                indices[iCount++] = b;
                indices[iCount++] = b + 1;
                indices[iCount++] = b + 2;
            }
        }
    }

    if (vCount > FLOWER_TEMPLATE_MAX_VERTS || iCount > FLOWER_TEMPLATE_MAX_INDICES)
        return false;

    tmpl->vao = rlLoadVertexArray();
    if (!tmpl->vao || !rlEnableVertexArray(tmpl->vao))
    {
        FlowerParametric_UnloadTemplate(tmpl);
        return false;
    }
    tmpl->vertices = rlLoadVertexBuffer(verts, vCount * (int)sizeof(Vector3), false);
    if (!tmpl->vertices)
    {
        rlDisableVertexArray();
        FlowerParametric_UnloadTemplate(tmpl);
        return false;
    }
    rlSetVertexAttribute(0, 3, RL_FLOAT, false, (int)sizeof(Vector3), 0);
    rlEnableVertexAttribute(0);
    tmpl->indices = rlLoadVertexBufferElement(indices, iCount * (int)sizeof(unsigned short), false);
    rlDisableVertexArray();
    tmpl->vertexCount = vCount;
    tmpl->indexCount = iCount;
    if (tmpl->vao == 0 || tmpl->vertices == 0 || tmpl->indices == 0)
    {
        FlowerParametric_UnloadTemplate(tmpl);
        return false;
    }
    return true;
}

static bool FlowerParametric_Init(void)
{
    Nature_InitFlowerEnvFlags();
    if (s_flowerRendererLegacy)
        return false;
    if (s_flowerTemplatesReady)
        return true;

    const Shader vis = FlowerParametric_GetShader(false);
    const Shader shd = FlowerParametric_GetShader(true);
    if (!vis.locs || !shd.locs || vis.id == 0 || vis.id == rlGetShaderIdDefault() ||
        shd.id == 0 || shd.id == rlGetShaderIdDefault() ||
        s_flowerInstanceTexLoc[0] < 0)
        return false;

    for (int lod = 0; lod < FLOWER_PARAMETRIC_LODS; lod++)
    {
        if (!FlowerParametric_BuildTemplate(&s_flowerTemplates[lod], lod))
        {
            for (int j = 0; j < lod; j++)
                FlowerParametric_UnloadTemplate(&s_flowerTemplates[j]);
            return false;
        }
    }
    s_flowerTemplatesReady = true;
    return true;
}

static Model Nature_BuildFlowerShadowModel(const MapFlowerPlacement *placements, int count)
{
    if (!placements || count <= 0)
        return (Model){0};
    if (count > INT_MAX / 6)
        return (Model){0};
    Mesh mesh = Nature_AllocMesh(count * 6);
    if (!mesh.vertices)
        return (Model){0};
    int cursor = 0;
    static const Vector2 uv[6] = {
        {0.0f, 0.0f},
        {0.0f, 1.0f},
        {1.0f, 1.0f},
        {0.0f, 0.0f},
        {1.0f, 1.0f},
        {1.0f, 0.0f},
    };
    const Color rootShade = {245, 245, 245, 255};
    const Color tipShade = {210, 210, 210, 255};
    for (int i = 0; i < count; i++)
    {
        const MapFlowerPlacement *flower = &placements[i];
        const float width = fmaxf(flower->bloomRadius * 1.48f, 0.088f);
        Vector3 root = flower->position;
        root.y += 0.016f;
        const Vector3 encoded = {flower->height * 1.08f, width, flower->phase};
        for (int vertex = 0; vertex < 6; vertex++)
        {
            const Color shade = (vertex < 2 || vertex == 3) ? rootShade : tipShade;
            Nature_SetVertex(&mesh, cursor, root, encoded, flower->phase, 0.0f, shade);
            mesh.texcoords[cursor * 2 + 0] = uv[vertex].x;
            mesh.texcoords[cursor * 2 + 1] = uv[vertex].y;
            cursor++;
        }
    }
    return Nature_ModelFromMesh(mesh, FlowerShadow_GetShader());
}

static inline bool Nature_KeepFarFlower(const MapFlowerPlacement *flower)
{
    uint32_t ux, uz, up;
    memcpy(&ux, &flower->position.x, sizeof(ux));
    memcpy(&uz, &flower->position.z, sizeof(uz));
    memcpy(&up, &flower->phase, sizeof(up));
    const unsigned int seed = (unsigned int)((ux * 73856093u) ^ (uz * 19349663u) ^ (up * 83492791u));
    return Nature_Hash01(seed) < 0.80f;
}

static Color Nature_GetSpeciesCenterColor(int variant)
{
    switch (variant)
    {
    case 8:
        return (Color){238, 232, 214, 255}; // 8: Bạch Miên Cỏ Lau: lõi bông bạc kem
    case 9:
        return (Color){252, 204, 52, 255}; // 9: Kim Sa Liên: nhụy vàng nghệ rực
    case 10:
        return (Color){228, 168, 28, 255}; // 10: Hoàng Thứ Hoa: nhụy hổ phách khô hạn
    case 11:
        return (Color){255, 196, 64, 255}; // 11: Hỏa Liên Thảo: lõi dung nham phát sáng
    case 12:
        return (Color){242, 234, 198, 255}; // 12: Kim Ngân Linh Thảo: lõi tinh thể kim ngân
    default:
        break;
    }
    switch (variant & 7)
    {
    case 0:
        return (Color){248, 185, 22, 255}; // 0: Bạch Cúc / Tuyết Liên: nhụy hoàng kim
    case 1:
        return (Color){195, 115, 18, 255}; // 1: Hoàng Anh / Kim Cúc: nhụy cam hổ phách
    case 2:
        return (Color){250, 175, 68, 255}; // 2: Bỉ Ngạn Hoa: đầu tua nhụy ánh kim đỏ
    case 3:
        return (Color){165, 245, 232, 255}; // 3: U Lan Linh Thảo: tâm ngọc bích phát sáng
    case 4:
        return (Color){238, 165, 24, 255}; // 4: Vân Mộng Đào Thảo: nhụy mật ong
    case 5:
        return (Color){245, 200, 32, 255}; // 5: Tử Linh Đang: nhụy chuông vàng tươi
    case 6:
        return (Color){92, 58, 128, 255}; // 6: Huân Y Thảo: nhụy tím sẫm
    case 7:
        return (Color){242, 198, 42, 255}; // 7: Ngọc Lan: nhụy kim quang
    default:
        return (Color){248, 185, 22, 255};
    }
}

// 3D Far-LOD & shadow caster: 1 stem tri + 3 cupped 3D petal tris (12 verts = 4 tris/flower).
static Model Nature_BuildFlowerFarModel(const MapFlowerPlacement *placements, int count,
                                        Color stemColor, bool texturedBloom,
                                        int atlasColumns, int atlasRows)
{
    if (!placements || count <= 0)
        return (Model){0};

    int selected = 0;
    for (int i = 0; i < count; i++)
    {
        if (Nature_KeepFarFlower(&placements[i]))
            selected++;
    }
    const bool forceFirst = (selected == 0);
    if (forceFirst)
        selected = 1;

    const int vertsPerFarFlower = texturedBloom ? 6 : 12;
    if (selected > INT_MAX / vertsPerFarFlower)
        return (Model){0};
    Mesh mesh = Nature_AllocMesh(selected * vertsPerFarFlower);
    if (!mesh.vertices)
        return (Model){0};

    Nature_InitFlowerSpeciesOverride();
    int cursor = 0;
    const float invCols = 1.0f / (float)atlasColumns;
    const float invRows = 1.0f / (float)atlasRows;
    const float insetU = 0.008f * invCols;
    const float insetV = 0.008f * invRows;
    const int variantCount = atlasColumns * atlasRows;
    const Color rootStemCol = Nature_ScaleColor(stemColor, 0.78f);

    for (int i = 0; i < count; i++)
    {
        const MapFlowerPlacement *flower = &placements[i];
        if (!Nature_KeepFarFlower(flower) && !(forceFirst && i == 0))
            continue;
        const int variant = Nature_ResolveFlowerVariant(flower);
        const Color petalCol = Nature_ResolveFlowerPetalColor(flower, variant);
        const Color centerCol = Nature_GetSpeciesCenterColor(variant);

        const float phase = flower->phase;
        const float h = flower->height;
        const Vector3 base = flower->position;
        const float leanAngle = flower->rotationDeg * DEG2RAD * 0.73f + phase * 3.14f;
        const float lean = h * 0.22f;
        float sinLean, cosLean;
        Nature_FastSinCos(leanAngle, &sinLean, &cosLean);
        const Vector3 head = {base.x + cosLean * lean, base.y + h * 0.94f, base.z + sinLean * lean};

        const float stemAngle = flower->rotationDeg * DEG2RAD;
        float sinStem, cosStem, sinPhase, cosPhase;
        Nature_FastSinCos(stemAngle, &sinStem, &cosStem);
        Nature_FastSinCos(phase * 6.28f, &sinPhase, &cosPhase);
        const float tiltAmount = 0.22f + 0.08f * sinPhase;

        const Vector3 headNormal = Nature_FastNormalize((Vector3){cosLean * tiltAmount, 0.96f, sinLean * tiltAmount});
        const Vector3 refRight = {cosStem, 0.0f, sinStem};
        const Vector3 right = Nature_FastNormalize(Vector3Subtract(refRight, Vector3Scale(headNormal, Vector3DotProduct(refRight, headNormal))));
        const Vector3 forward = Vector3CrossProduct(headNormal, right);
        const float petalScale = (flower->petalLengthScale > 0.0f) ? flower->petalLengthScale : 1.0f;
        const float radius = flower->bloomRadius * petalScale * 1.25f;

        if (texturedBloom)
        {
            const int cell = variant % variantCount;
            const int column = cell % atlasColumns;
            const int row = cell / atlasColumns;
            const Vector4 uvRect = {
                (float)column * invCols + insetU,
                (float)row * invRows + insetV,
                (float)(column + 1) * invCols - insetU,
                (float)(row + 1) * invRows - insetV,
            };
            const Vector3 p0 = Vector3Add(head, Vector3Scale(Vector3Add(Vector3Negate(right), Vector3Negate(forward)), radius));
            const Vector3 p1 = Vector3Add(head, Vector3Scale(Vector3Subtract(right, forward), radius));
            const Vector3 p2 = Vector3Add(head, Vector3Scale(Vector3Add(right, forward), radius));
            const Vector3 p3 = Vector3Add(head, Vector3Scale(Vector3Subtract(forward, right), radius));
            Nature_AddTexturedBloom(&mesh, &cursor, p0, p1, p2, p3, headNormal,
                                    phase, petalCol, uvRect);
        }
        else
        {
            const float stemHalfW = fmaxf(0.012f, flower->bloomRadius * 0.16f);
            const Vector3 stemSide = Vector3Scale(right, stemHalfW);
            const int stemIdx = cursor;
            Nature_SetVertex(&mesh, cursor++, Vector3Subtract(base, stemSide), right, phase, 0.0f, rootStemCol);
            Nature_SetVertex(&mesh, cursor++, Vector3Add(base, stemSide), right, phase, 0.0f, rootStemCol);
            Nature_SetVertex(&mesh, cursor++, head, headNormal, phase, 0.90f, stemColor);
            Nature_SetUv2(&mesh, stemIdx + 0, -1.0f, 0.0f);
            Nature_SetUv2(&mesh, stemIdx + 1, 1.0f, 0.0f);
            Nature_SetUv2(&mesh, stemIdx + 2, 0.0f, 0.9f);

            const Color cCore = Nature_LerpColor(centerCol, petalCol, 0.45f);
            const Color cTip = Nature_ScaleColor(petalCol, 1.08f);
            const float cupLift = (variant == 5) ? (-radius * 0.25f) : (radius * 0.28f);
            const Vector3 normalLift = Vector3Scale(headNormal, cupLift);
            for (int p = 0; p < 3; p++)
            {
                const float aMid = stemAngle + (float)p * 2.0943951f;
                float sinL, cosL, sinR, cosR;
                Nature_FastSinCos(aMid - 0.72f, &sinL, &cosL);
                Nature_FastSinCos(aMid + 0.72f, &sinR, &cosR);
                const Vector3 dL = Vector3Add(Vector3Scale(right, cosL * radius), Vector3Scale(forward, sinL * radius));
                const Vector3 dR = Vector3Add(Vector3Scale(right, cosR * radius), Vector3Scale(forward, sinR * radius));
                const Vector3 pL = Vector3Add(head, Vector3Add(dL, normalLift));
                const Vector3 pR = Vector3Add(head, Vector3Add(dR, normalLift));
                const Vector3 nPetal = Nature_FastNormalize(Vector3Add(headNormal, Vector3Scale(Vector3Add(dL, dR), 0.35f)));

                const int baseIdx = cursor;
                Nature_SetVertex(&mesh, cursor++, head, nPetal, phase, 0.88f, cCore);
                Nature_SetVertex(&mesh, cursor++, pL, nPetal, phase, 1.00f, cTip);
                Nature_SetVertex(&mesh, cursor++, pR, nPetal, phase, 1.00f, cTip);
                Nature_SetUv2(&mesh, baseIdx + 0, 0.0f, 0.0f);
                Nature_SetUv2(&mesh, baseIdx + 1, -1.0f, 1.0f);
                Nature_SetUv2(&mesh, baseIdx + 2, 1.0f, 1.0f);
            }
        }
    }
    return Nature_ModelFromMesh(mesh, Nature_GetShader(true));
}

// Số lượng đỉnh phần Đài Hoa 3D theo từng loài (Variant 0..7)
static inline int Nature_FlowerBloomVertexCount(int variant, bool textured)
{
    if (textured)
        return 30;
    switch (variant & 7)
    {
    case 0:
    case 4:
    case 7:
        return 108;
    case 1:
    case 2:
        return 96;
    case 3:
    case 5:
    case 6:
        return 84;
    default:
        return 96;
    }
}

typedef enum
{
    PETAL_SHAPE_OVAL,
    PETAL_SHAPE_LANCEOLATE,
    PETAL_SHAPE_OBCORDATE,
    PETAL_SHAPE_SPATULATE,
} PetalShapeType;

typedef struct
{
    PetalShapeType shape;
    float wMax;
    float length;
    float exponent;
    float tPeak;
    float notchDepth;
    float curveAmount;
    float twistAmount;
} PetalParams;

typedef struct
{
    float len;
    float w0, w1, w2;
    float dy0, dy1, dy2, dyApex;
    float cup0, cup1, cup2;
    float sin1, cos1, sin2, cos2;
    bool hasTwist;
} PetalEvalCache;

static inline float Nature_EvalPetalWidth(float t, const PetalParams *p)
{
    if (t <= 0.0f)
        return 0.002f;
    if (t >= 1.0f)
        return 0.000f;

    switch (p->shape)
    {
    case PETAL_SHAPE_OVAL:
    {
        float s, c;
        Nature_FastSinCos(PI * powf(t, 0.55f), &s, &c);
        if (s <= 0.0f)
            return 0.0f;
        const float n = (p->exponent > 0.0f) ? p->exponent : 0.60f;
        const float baseTaper = fminf(1.0f, t * (1.0f / 0.15f));
        return p->wMax * powf(s, n) * baseTaper;
    }
    case PETAL_SHAPE_LANCEOLATE:
    {
        const float tPeak = (p->tPeak > 0.05f) ? p->tPeak : 0.30f;
        if (t < tPeak)
            return p->wMax * sqrtf(t / tPeak);
        return p->wMax * powf((1.0f - t) / (1.0f - tPeak), 1.80f);
    }
    case PETAL_SHAPE_OBCORDATE:
    {
        float s, c;
        Nature_FastSinCos(PI * t, &s, &c);
        if (s < 0.0f)
            s = 0.0f;
        const float wBase = p->wMax * powf(s, 1.20f);
        float notch = 0.0f;
        if (t > 0.80f)
        {
            const float dt = (t - 1.0f) * (1.0f / 0.08f);
            const float depth = (p->notchDepth > 0.0f) ? p->notchDepth : (p->wMax * 0.40f);
            notch = depth * expf(-0.5f * dt * dt);
        }
        return fmaxf(0.003f, wBase - notch);
    }
    case PETAL_SHAPE_SPATULATE:
    {
        const float tPeak = (p->tPeak > 0.05f) ? p->tPeak : 0.75f;
        if (t < tPeak)
            return p->wMax * powf(t / tPeak, 0.65f);
        return p->wMax * powf((1.0f - t) / (1.0f - tPeak), 1.40f);
    }
    default:
    {
        float s, c;
        Nature_FastSinCos(PI * t, &s, &c);
        return p->wMax * s;
    }
    }
}

static inline float Nature_EvalPetalElevation(float t, const PetalParams *p)
{
    float s, c;
    Nature_FastSinCos(t * 1.5707963f, &s, &c);
    const float t2 = t * t;
    const float conical = p->length * 0.26f * (t * 0.85f + 0.15f * t2);
    return conical + p->curveAmount * (s * 1.25f - 0.25f * t2);
}

static inline void Nature_PreparePetalEvalCache(const PetalParams *p, PetalEvalCache *out)
{
    const float t0 = 0.05f;
    const float t1 = 0.48f;
    const float t2 = 0.84f;

    out->len = p->length;
    out->w0 = Nature_EvalPetalWidth(t0, p);
    out->w1 = Nature_EvalPetalWidth(t1, p);
    out->w2 = Nature_EvalPetalWidth(t2, p);

    out->dy0 = Nature_EvalPetalElevation(t0, p) + 0.003f;
    out->dy1 = Nature_EvalPetalElevation(t1, p);
    out->dy2 = Nature_EvalPetalElevation(t2, p);
    out->dyApex = Nature_EvalPetalElevation(1.0f, p);

    out->cup0 = out->w0 * 0.26f;
    out->cup1 = out->w1 * 0.38f;
    out->cup2 = out->w2 * 0.26f;

    out->hasTwist = (fabsf(p->twistAmount) > 0.001f);
    if (out->hasTwist)
    {
        Nature_FastSinCos(p->twistAmount * t1, &out->sin1, &out->cos1);
        Nature_FastSinCos(p->twistAmount * t2, &out->sin2, &out->cos2);
    }
    else
    {
        out->sin1 = 0.0f;
        out->cos1 = 1.0f;
        out->sin2 = 0.0f;
        out->cos2 = 1.0f;
    }
}

// Dựng cánh hoa 3D 2 đốt khum lòng chảo (12 đỉnh = 4 tam giác) kèm tọa độ (u, v) chuẩn cho SSS & Gân hoa
static void Nature_AddParametricPetalCached(Mesh *mesh, int *cursor,
                                            Vector3 head, Vector3 headNormal, Vector3 dir, Vector3 side,
                                            const PetalEvalCache *ec, float phase,
                                            Color cBase, Color cMid, Color cTip)
{
    const float len = ec->len;
    const float t0 = 0.05f;
    const float t1 = 0.48f;
    const float t2 = 0.84f;

    Vector3 side1 = side;
    Vector3 side2 = side;
    if (ec->hasTwist)
    {
        side1 = Vector3Add(Vector3Scale(side, ec->cos1), Vector3Scale(headNormal, ec->sin1 * len * 0.12f));
        side2 = Vector3Add(Vector3Scale(side, ec->cos2), Vector3Scale(headNormal, ec->sin2 * len * 0.16f));
    }

    const Vector3 p0 = Vector3Add(head, Vector3Add(Vector3Scale(dir, len * t0), Vector3Scale(headNormal, ec->dy0)));
    const Vector3 p1 = Vector3Add(head, Vector3Add(Vector3Scale(dir, len * t1), Vector3Scale(headNormal, ec->dy1)));
    const Vector3 p2 = Vector3Add(head, Vector3Add(Vector3Scale(dir, len * t2), Vector3Scale(headNormal, ec->dy2)));
    const Vector3 pApex = Vector3Add(head, Vector3Add(Vector3Scale(dir, len), Vector3Scale(headNormal, ec->dyApex)));

    const Vector3 b0 = Vector3Add(Vector3Subtract(p0, Vector3Scale(side, ec->w0)), Vector3Scale(headNormal, ec->cup0));
    const Vector3 b1 = Vector3Add(Vector3Add(p0, Vector3Scale(side, ec->w0)), Vector3Scale(headNormal, ec->cup0));

    const Vector3 m0 = Vector3Add(Vector3Subtract(p1, Vector3Scale(side1, ec->w1)), Vector3Scale(headNormal, ec->cup1));
    const Vector3 m1 = Vector3Add(Vector3Add(p1, Vector3Scale(side1, ec->w1)), Vector3Scale(headNormal, ec->cup1));

    const Vector3 s1 = Vector3Add(Vector3Add(p2, Vector3Scale(side2, ec->w2)), Vector3Scale(headNormal, ec->cup2));

    const Vector3 baseN0 = Vector3Add(Vector3Scale(dir, 0.22f), Vector3Scale(headNormal, 0.86f));
    const Vector3 sideN0 = Vector3Scale(side, 0.40f);
    const Vector3 nL0 = Nature_FastNormalize(Vector3Add(baseN0, sideN0));
    const Vector3 nR0 = Nature_FastNormalize(Vector3Subtract(baseN0, sideN0));

    const Vector3 baseN1 = Vector3Add(Vector3Scale(dir, 0.45f), Vector3Scale(headNormal, 0.76f));
    const Vector3 sideN1 = Vector3Scale(side1, 0.44f);
    const Vector3 nL1 = Nature_FastNormalize(Vector3Add(baseN1, sideN1));
    const Vector3 nR1 = Nature_FastNormalize(Vector3Subtract(baseN1, sideN1));

    const Vector3 nTip = Nature_FastNormalize(Vector3Add(Vector3Scale(dir, 0.72f), Vector3Scale(headNormal, 0.64f)));

    const int baseIdx = *cursor;
    Nature_SetVertex(mesh, baseIdx + 0, b0, nL0, phase, 0.76f, cBase);
    Nature_SetVertex(mesh, baseIdx + 1, b1, nR0, phase, 0.76f, cBase);
    Nature_SetVertex(mesh, baseIdx + 2, m1, nR1, phase, 0.90f, cMid);
    Nature_SetVertex(mesh, baseIdx + 3, b0, nL0, phase, 0.76f, cBase);
    Nature_SetVertex(mesh, baseIdx + 4, m1, nR1, phase, 0.90f, cMid);
    Nature_SetVertex(mesh, baseIdx + 5, m0, nL1, phase, 0.90f, cMid);

    Nature_SetVertex(mesh, baseIdx + 6, m0, nL1, phase, 0.90f, cMid);
    Nature_SetVertex(mesh, baseIdx + 7, m1, nR1, phase, 0.90f, cMid);
    Nature_SetVertex(mesh, baseIdx + 8, s1, nTip, phase, 0.96f, cTip);
    Nature_SetVertex(mesh, baseIdx + 9, m0, nL1, phase, 0.90f, cMid);
    Nature_SetVertex(mesh, baseIdx + 10, s1, nTip, phase, 0.96f, cTip);
    Nature_SetVertex(mesh, baseIdx + 11, pApex, nTip, phase, 1.00f, cTip);

    Nature_SetUv2(mesh, baseIdx + 0, -0.65f, t0);
    Nature_SetUv2(mesh, baseIdx + 1, 0.65f, t0);
    Nature_SetUv2(mesh, baseIdx + 2, 1.00f, t1);
    Nature_SetUv2(mesh, baseIdx + 3, -0.65f, t0);
    Nature_SetUv2(mesh, baseIdx + 4, 1.00f, t1);
    Nature_SetUv2(mesh, baseIdx + 5, -1.00f, t1);

    Nature_SetUv2(mesh, baseIdx + 6, -1.00f, t1);
    Nature_SetUv2(mesh, baseIdx + 7, 1.00f, t1);
    Nature_SetUv2(mesh, baseIdx + 8, 0.75f, t2);
    Nature_SetUv2(mesh, baseIdx + 9, -1.00f, t1);
    Nature_SetUv2(mesh, baseIdx + 10, 0.75f, t2);
    Nature_SetUv2(mesh, baseIdx + 11, 0.00f, 1.0f);
    *cursor = baseIdx + 12;
}

// Đài nhụy 3D hình chóp tứ giác khum (12 đỉnh = 4 tam giác)
static void Nature_AddFlowerCenterDome(Mesh *mesh, int *cursor,
                                       Vector3 head, Vector3 headNormal,
                                       Vector3 headRight, Vector3 headForward,
                                       float cR, float cHeight, float phase, Color centerColor)
{
    static const float kQuadCos[5] = {1.0f, 0.0f, -1.0f, 0.0f, 1.0f};
    static const float kQuadSin[5] = {0.0f, 1.0f, 0.0f, -1.0f, 0.0f};
    static const float kMidCos[4] = {0.70710678f, -0.70710678f, -0.70710678f, 0.70710678f};
    static const float kMidSin[4] = {0.70710678f, 0.70710678f, -0.70710678f, -0.70710678f};

    const Vector3 apex = Vector3Add(head, Vector3Scale(headNormal, cHeight * 1.45f));
    const Vector3 rimLift = Vector3Add(head, Vector3Scale(headNormal, 0.004f));
    const Color apexColor = Nature_ScaleColor(centerColor, 1.25f);
    const Color rimColor = Nature_ScaleColor(centerColor, 0.52f);

    for (int s = 0; s < 4; s++)
    {
        const Vector3 rad0 = Vector3Add(Vector3Scale(headRight, kQuadCos[s] * cR),
                                        Vector3Scale(headForward, kQuadSin[s] * cR));
        const Vector3 rad1 = Vector3Add(Vector3Scale(headRight, kQuadCos[s + 1] * cR),
                                        Vector3Scale(headForward, kQuadSin[s + 1] * cR));
        const Vector3 r0 = Vector3Add(rimLift, rad0);
        const Vector3 r1 = Vector3Add(rimLift, rad1);

        const Vector3 midRad = Vector3Add(Vector3Scale(headRight, kMidCos[s] * 0.55f),
                                          Vector3Scale(headForward, kMidSin[s] * 0.55f));
        const Vector3 norm = Nature_FastNormalize(Vector3Add(midRad, Vector3Scale(headNormal, 0.84f)));

        const int baseIdx = *cursor;
        Nature_SetVertex(mesh, baseIdx + 0, apex, headNormal, phase, 0.96f, apexColor);
        Nature_SetVertex(mesh, baseIdx + 1, r0, norm, phase, 0.86f, rimColor);
        Nature_SetVertex(mesh, baseIdx + 2, r1, norm, phase, 0.86f, rimColor);
        Nature_SetUv2(mesh, baseIdx + 0, 0.0f, 0.15f);
        Nature_SetUv2(mesh, baseIdx + 1, -0.5f, 0.05f);
        Nature_SetUv2(mesh, baseIdx + 2, 0.5f, 0.05f);
        *cursor = baseIdx + 3;
    }
}

static void FlowerParametric_PackPixels(const MapFlowerPlacement *placements, int count, float *pixels, int baseIndex)
{
    for (int i = 0; i < count; i++)
    {
        const MapFlowerPlacement *flower = &placements[i];
        const int dstIdx = baseIndex + i;
        const int row = dstIdx >> 8;
        const int col = (dstIdx & 255) * 2;
        const size_t base = ((size_t)row * 512u + (size_t)col) * 4u;
        float fracPhase = isfinite(flower->phase) ? (flower->phase - floorf(flower->phase)) : 0.0f;
        if (fracPhase < 0.0f)
            fracPhase += 1.0f;
        if (fracPhase > 0.9995f)
            fracPhase = 0.9995f; // Strictly < 1.0 in float32 at 1200.0f
        int rawVar = (int)flower->bloomVariant;
        if (rawVar < 0 || rawVar > 12)
            rawVar &= 7;
        const float pScale = (isfinite(flower->petalLengthScale) && flower->petalLengthScale > 0.0f)
                                 ? flower->petalLengthScale
                                 : 1.0f;
        const int packedRGB = ((int)flower->petalColor.r << 16) |
                              ((int)flower->petalColor.g << 8) |
                              (int)flower->petalColor.b;

        pixels[base + 0] = flower->position.x;
        pixels[base + 1] = flower->position.y;
        pixels[base + 2] = flower->position.z;
        pixels[base + 3] = (float)rawVar * 100.0f + fracPhase;

        pixels[base + 4] = isfinite(flower->height) ? flower->height : 0.35f;
        pixels[base + 5] = (isfinite(flower->bloomRadius) ? flower->bloomRadius : 0.08f) * pScale;
        pixels[base + 6] = isfinite(flower->rotationDeg) ? (flower->rotationDeg * DEG2RAD) : 0.0f;
        pixels[base + 7] = (float)packedRGB;
    }
}

static Texture2D FlowerParametric_CreateSharedAtlas(const MapFlowerPlacement *placements, int totalCount)
{
    Texture2D tex = {0};
    if (!placements || totalCount <= 0)
        return tex;
    const int rows = 1 + (totalCount - 1) / 256;
    const size_t rowBytes = 512u * 4u * sizeof(float);
    if ((size_t)rows > (size_t)INT_MAX / rowBytes)
        return tex;
    const size_t atlasBytes = (size_t)rows * rowBytes;
    float *pixels = (float *)MemAlloc((unsigned int)atlasBytes);
    if (!pixels)
        return tex;
    const size_t usedBytes = (size_t)totalCount * 8u * sizeof(float);
    memset((unsigned char *)pixels + usedBytes, 0, atlasBytes - usedBytes);
    FlowerParametric_PackPixels(placements, totalCount, pixels, 0);
    Image instImg = {
        .data = pixels,
        .width = 512,
        .height = rows,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,
    };
    tex = LoadTextureFromImage(instImg);
    MemFree(pixels);
    if (tex.id != 0)
    {
        SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        SetTextureWrap(tex, TEXTURE_WRAP_CLAMP);
    }
    return tex;
}

static float Nature_FlowerExtent(const MapFlowerPlacement *flower)
{
    const float scale = isfinite(flower->petalLengthScale) && flower->petalLengthScale > 0.0f
                      ? flower->petalLengthScale : 1.0f;
    const float radius = isfinite(flower->bloomRadius) ? fabsf(flower->bloomRadius) : 0.08f;
    const float h = isfinite(flower->height) ? fabsf(flower->height) : 0.35f;
    return fmaxf(0.54f * h + 0.016f, 0.22f * h + 1.8f * radius * scale);
}

static bool FlowerParametric_BuildCasterBounds(const MapFlowerPlacement *placements, int count, BoundingBox *out)
{
    if (!placements || count <= 0)
        return false;
    BoundingBox bounds = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (int i = 0; i < count; i++)
    {
        const MapFlowerPlacement *flower = &placements[i];
        const Vector3 root = flower->position;
        if (!isfinite(root.x) || !isfinite(root.y) || !isfinite(root.z))
            return false;
        const float stem = fmaxf(isfinite(flower->height) ? flower->height : 0.35f, 0.16f);
        // flower_parametric_shadow.vs: stem arch peaks at .34h and the
        // rotated head offsets fit in .20h. Leaf reach is at most .461h
        // plus width, which is bounded by .036h + .016m.
        const float reach = fmaxf(0.54f * stem + 0.016f, Nature_FlowerExtent(flower));
        bounds.min = Vector3Min(bounds.min, (Vector3){root.x - reach, root.y, root.z - reach});
        bounds.max = Vector3Max(bounds.max, (Vector3){root.x + reach, root.y + 1.20f * stem, root.z + reach});
    }
    *out = bounds;
    return true;
}

MapFlowerField MapProp_CreateFlowerField(const MapFlowerPlacement *placements, int count,
                                         Color stemColor, Color centerColor,
                                         const char *petalTexturePath, float alphaCutoff,
                                         int atlasColumns, int atlasRows)
{
    (void)centerColor;
    MapFlowerField field = {0};
    if (!placements || count <= 0)
        return field;

    Nature_InitFlowerEnvFlags();
    Nature_InitFlowerSpeciesOverride();

    if (atlasColumns > 0 && atlasRows > 0 && atlasColumns > INT_MAX / atlasRows)
        return field;
    const float extent0 = Nature_FlowerExtent(&placements[0]);
    Vector3 boundsMin = {
        placements[0].position.x - extent0,
        placements[0].position.y,
        placements[0].position.z - extent0};
    Vector3 boundsMax = {
        placements[0].position.x + extent0,
        placements[0].position.y + placements[0].height + extent0,
        placements[0].position.z + extent0};
    for (int i = 1; i < count; i++)
    {
        const MapFlowerPlacement *flower = &placements[i];
        const float extent = Nature_FlowerExtent(flower);
        boundsMin.x = fminf(boundsMin.x, flower->position.x - extent);
        boundsMin.y = fminf(boundsMin.y, flower->position.y);
        boundsMin.z = fminf(boundsMin.z, flower->position.z - extent);
        boundsMax.x = fmaxf(boundsMax.x, flower->position.x + extent);
        boundsMax.y = fmaxf(boundsMax.y, flower->position.y + flower->height + extent);
        boundsMax.z = fmaxf(boundsMax.z, flower->position.z + extent);
    }

    field.textured = (petalTexturePath != NULL);
    if (atlasColumns < 1)
        atlasColumns = 1;
    if (atlasRows < 1)
        atlasRows = 1;

    const GfxQuality quality = GfxQuality_Get();
    const bool useParametricFlowers = (s_flowerParametricEnvMode >= 0)
                                          ? (s_flowerParametricEnvMode != 0)
                                          : (quality >= GFX_MED);

    if (useParametricFlowers && !field.textured && FlowerParametric_Init())
    {
        Texture2D instTex = FlowerParametric_CreateSharedAtlas(placements, count);
        if (instTex.id != 0)
        {
            field.instanceTexture = instTex;
            field.parametric = true;
            field.instanceCount = count;
            field.instanceOffset = 0;
            field.ownsInstanceTexture = true;
            field.farReady = true;
            field.shadowReady = false;
            field.alphaCutoff = 0.0f;
            field.boundsCenter = Vector3Scale(Vector3Add(boundsMin, boundsMax), 0.5f);
            field.boundsRadius = Vector3Distance(boundsMin, boundsMax) * 0.5f;
            if (!Nature_UseLegacyCasterPath())
                field.shadowBoundsReady = FlowerParametric_BuildCasterBounds(placements, count, &field.shadowBounds);
            field.drawDistance = 125.0f;
            field.lodDistance = 28.0f;
            field.shadowDistance = 20.0f;
            field.ready = true;
            return field;
        }
    }

    // Mobile Low: dùng trực tiếp mô hình 3D tối giản 12 đỉnh/bông để giảm ~88% bộ nhớ đỉnh & load time
    if (quality == GFX_LOW && !field.textured)
    {
        field.textured = false;
        field.model = Nature_BuildFlowerFarModel(placements, count, stemColor, false,
                                                 atlasColumns, atlasRows);
        field.farReady = false;
        field.shadowReady = false;
        field.alphaCutoff = 0.35f;
        field.boundsCenter = Vector3Scale(Vector3Add(boundsMin, boundsMax), 0.5f);
        field.boundsRadius = Vector3Distance(boundsMin, boundsMax) * 0.5f;
        if (!Nature_UseLegacyCasterPath())
            field.shadowBoundsReady = Nature_BuildCasterMeshBounds(&field.model, &field.shadowBounds);
        field.drawDistance = 56.0f;
        field.lodDistance = 18.0f;
        field.shadowDistance = 0.0f;
        field.ready = (field.model.meshCount > 0);
        return field;
    }

    (void)NatureShadow_GetShader();
    const int kStemAndFoliageVerts = 30;
    int vertexCount = 0;
    for (int i = 0; i < count; i++)
    {
        const int variant = Nature_ResolveFlowerVariant(&placements[i]);
        const int added = kStemAndFoliageVerts + Nature_FlowerBloomVertexCount(variant, field.textured);
        if (vertexCount > INT_MAX - added)
            return (MapFlowerField){0};
        vertexCount += added;
    }

    Mesh mesh = Nature_AllocMesh(vertexCount);
    if (!mesh.vertices)
        return (MapFlowerField){0};

    int cursor = 0;
    const float invCols = 1.0f / (float)atlasColumns;
    const float invRows = 1.0f / (float)atlasRows;
    const float insetU = 0.008f * invCols;
    const float insetV = 0.008f * invRows;
    const int variantCount = atlasColumns * atlasRows;

    for (int i = 0; i < count; i++)
    {
        const MapFlowerPlacement *flower = &placements[i];
        const int variant = Nature_ResolveFlowerVariant(flower);
        const Color petalColor = Nature_ResolveFlowerPetalColor(flower, variant);

        const float phase = flower->phase;
        const float h = flower->height;
        const Vector3 base = flower->position;
        const float petalScale = (flower->petalLengthScale > 0.0f) ? flower->petalLengthScale : 1.0f;
        const float r = flower->bloomRadius * petalScale;
        const float stemAngle = flower->rotationDeg * DEG2RAD;

        // 1. Basal leaf blades
        const float basalScale = (variant == 2) ? 0.12f : ((variant == 3) ? 1.42f : 1.0f);
        const Color basalRoot = {34, 58, 24, 255};
        const Color basalTip = {66, 112, 44, 255};
        for (int b = 0; b < 2; b++)
        {
            const float bAngle = stemAngle + (float)b * PI + 0.42f;
            float sinB, cosB;
            Nature_FastSinCos(bAngle, &sinB, &cosB);
            const Vector3 bDir = {cosB, 0.0f, sinB};
            const Vector3 bSide = {-bDir.z * 0.024f * basalScale, 0.0f, bDir.x * 0.024f * basalScale};
            const float bLen = fmaxf(0.090f, flower->bloomRadius * 1.20f) * basalScale;
            const Vector3 r0 = {base.x - bSide.x, base.y + 0.002f, base.z - bSide.z};
            const Vector3 r1 = {base.x + bSide.x, base.y + 0.002f, base.z + bSide.z};
            const Vector3 rTip = {base.x + bDir.x * bLen, base.y + 0.036f * basalScale, base.z + bDir.z * bLen};
            const int bIdx = cursor;
            Nature_SetVertex(&mesh, cursor++, r0, (Vector3){0.0f, 1.0f, 0.0f}, phase, 0.0f, basalRoot);
            Nature_SetVertex(&mesh, cursor++, r1, (Vector3){0.0f, 1.0f, 0.0f}, phase, 0.0f, basalRoot);
            Nature_SetVertex(&mesh, cursor++, rTip, (Vector3){0.0f, 1.0f, 0.0f}, phase, 0.32f, basalTip);
            Nature_SetUv2(&mesh, bIdx + 0, -1.0f, 0.0f);
            Nature_SetUv2(&mesh, bIdx + 1, 1.0f, 0.0f);
            Nature_SetUv2(&mesh, bIdx + 2, 0.0f, 0.5f);
        }

        // 2. Cuống hoa cong mềm mại 2 đoạn
        const float stemWidth = fmaxf(0.0052f, flower->bloomRadius * 0.078f);
        const float stemLeanAngle = stemAngle * 0.73f + phase * 3.14f;
        const float stemLean = h * 0.22f;
        float stemDirZ, stemDirX;
        Nature_FastSinCos(stemLeanAngle, &stemDirZ, &stemDirX);
        const Vector3 stemP0 = base;
        const Vector3 midStem = {base.x + stemDirX * (stemLean * 0.38f), base.y + h * 0.52f, base.z + stemDirZ * (stemLean * 0.38f)};
        const Vector3 head = {base.x + stemDirX * stemLean, base.y + h * 0.94f, base.z + stemDirZ * stemLean};

        const Color effStemCol = (variant == 2) ? (Color){78, 36, 38, 255} : stemColor;
        float sinStem, cosStem;
        Nature_FastSinCos(stemAngle, &sinStem, &cosStem);
        const Vector3 sideA = {cosStem * stemWidth, 0.0f, sinStem * stemWidth};
        const Vector3 normA = {-sinStem, 0.15f, cosStem};

        const Vector3 s0_0 = Vector3Subtract(stemP0, sideA);
        const Vector3 s0_1 = Vector3Add(stemP0, sideA);
        const Vector3 s0_2 = Vector3Add(midStem, Vector3Scale(sideA, 0.82f));
        const Vector3 s0_3 = Vector3Subtract(midStem, Vector3Scale(sideA, 0.82f));
        Nature_AddQuad(&mesh, &cursor, s0_0, s0_1, s0_2, s0_3, normA, phase, 0.0f, 0.5f,
                       Nature_ScaleColor(effStemCol, 0.75f), effStemCol);

        const Vector3 s1_2 = Vector3Add(head, Vector3Scale(sideA, 0.55f));
        const Vector3 s1_3 = Vector3Subtract(head, Vector3Scale(sideA, 0.55f));
        Nature_AddQuad(&mesh, &cursor, s0_3, s0_2, s1_2, s1_3, normA, phase, 0.5f, 0.90f,
                       effStemCol, Nature_ScaleColor(effStemCol, 1.08f));

        // 3. 2 Lá non giữa thân + 2 Đài hoa đỡ dưới đầu bông
        const float stemLeafScale = (variant == 2) ? 0.15f : 1.0f;
        for (int leaf = 0; leaf < 2; leaf++)
        {
            const float rootT = (leaf == 0) ? 0.42f : 0.68f;
            const float leafAngle = stemLeanAngle + ((leaf == 0) ? 1.45f : -1.45f);
            float sinL, cosL;
            Nature_FastSinCos(leafAngle, &sinL, &cosL);
            const Vector3 lDir = {cosL, 0.0f, sinL};
            const Vector3 lSide = {-lDir.z * 0.015f * stemLeafScale, 0.0f, lDir.x * 0.015f * stemLeafScale};
            const float lLen = fmaxf(0.054f, flower->bloomRadius * 0.82f) * stemLeafScale;
            const Vector3 lRoot = Vector3Lerp(stemP0, head, rootT);
            const Vector3 lTip = {lRoot.x + lDir.x * lLen, lRoot.y + lLen * 0.36f, lRoot.z + lDir.z * lLen};
            const int lIdx = cursor;
            Nature_SetVertex(&mesh, cursor++, Vector3Subtract(lRoot, lSide), (Vector3){0, 1, 0}, phase, rootT, effStemCol);
            Nature_SetVertex(&mesh, cursor++, Vector3Add(lRoot, lSide), (Vector3){0, 1, 0}, phase, rootT, effStemCol);
            Nature_SetVertex(&mesh, cursor++, lTip, (Vector3){0, 1, 0}, phase, rootT + 0.25f, Nature_ScaleColor(effStemCol, 1.22f));
            Nature_SetUv2(&mesh, lIdx + 0, -1.0f, 0.1f);
            Nature_SetUv2(&mesh, lIdx + 1, 1.0f, 0.1f);
            Nature_SetUv2(&mesh, lIdx + 2, 0.0f, 0.6f);
        }

        const float calyxLen = r * 0.48f;
        const Color calyxColor = Nature_ScaleColor(effStemCol, 0.88f);
        const Color calyxTipColor = Nature_ScaleColor(calyxColor, 1.2f);
        for (int c = 0; c < 2; c++)
        {
            const float cAngle = stemAngle + (float)c * PI + 0.785398f;
            float sinC, cosC;
            Nature_FastSinCos(cAngle, &sinC, &cosC);
            const Vector3 cDir = {cosC, 0.0f, sinC};
            const Vector3 cSide = {-cDir.z * calyxLen * 0.35f, 0.0f, cDir.x * calyxLen * 0.35f};
            const Vector3 cBasePt = {head.x, head.y - stemWidth * 0.5f, head.z};
            const Vector3 cTipPt = {head.x + cDir.x * calyxLen, head.y + stemWidth * 0.2f, head.z + cDir.z * calyxLen};
            const int cIdx = cursor;
            Nature_SetVertex(&mesh, cursor++, Vector3Subtract(cBasePt, cSide), (Vector3){0, 1, 0}, phase, 0.86f, calyxColor);
            Nature_SetVertex(&mesh, cursor++, Vector3Add(cBasePt, cSide), (Vector3){0, 1, 0}, phase, 0.86f, calyxColor);
            Nature_SetVertex(&mesh, cursor++, cTipPt, (Vector3){0, 1, 0}, phase, 0.92f, calyxTipColor);
            Nature_SetUv2(&mesh, cIdx + 0, -0.8f, 0.0f);
            Nature_SetUv2(&mesh, cIdx + 1, 0.8f, 0.0f);
            Nature_SetUv2(&mesh, cIdx + 2, 0.0f, 0.4f);
        }

        // 4. Lắp ráp Đài Hoa 3D theo từng loài đặc trưng
        float sinPhase, cosPhase;
        Nature_FastSinCos(phase * 6.28f, &sinPhase, &cosPhase);
        const float tiltAmount = 0.22f + 0.08f * sinPhase;
        const Vector3 headNormal = Nature_FastNormalize((Vector3){stemDirX * tiltAmount, 0.96f, stemDirZ * tiltAmount});
        const Vector3 refRight = {cosStem, 0.0f, sinStem};
        const Vector3 headRight = Nature_FastNormalize(Vector3Subtract(refRight, Vector3Scale(headNormal, Vector3DotProduct(refRight, headNormal))));
        const Vector3 headForward = Vector3CrossProduct(headNormal, headRight);
        const Color effCenterColor = Nature_GetSpeciesCenterColor(variant);

        if (field.textured)
        {
            const int cell = variant % variantCount;
            const int column = cell % atlasColumns;
            const int row = cell / atlasColumns;
            const Vector4 uvRect = {
                (float)column * invCols + insetU,
                (float)row * invRows + insetV,
                (float)(column + 1) * invCols - insetU,
                (float)(row + 1) * invRows - insetV,
            };

            const Vector3 p0 = {head.x + (-headRight.x - headForward.x) * r, head.y, head.z + (-headRight.z - headForward.z) * r};
            const Vector3 p1 = {head.x + (headRight.x - headForward.x) * r, head.y, head.z + (headRight.z - headForward.z) * r};
            const Vector3 p2 = {head.x + (headRight.x + headForward.x) * r, head.y, head.z + (headRight.z + headForward.z) * r};
            const Vector3 p3 = {head.x + (-headRight.x + headForward.x) * r, head.y, head.z + (-headRight.z + headForward.z) * r};
            Nature_AddTexturedBloom(&mesh, &cursor, p0, p1, p2, p3, headNormal, phase, petalColor, uvRect);

            const float a1 = stemAngle + 0.785398f;
            float sinA1, cosA1;
            Nature_FastSinCos(a1, &sinA1, &cosA1);
            const Vector3 r1 = {cosA1 * r, 0.0f, sinA1 * r};
            const Vector3 f1 = {-sinA1 * r, 0.0f, cosA1 * r};
            const float vH = r * 0.75f;
            const Vector3 q0 = {head.x - r1.x, head.y - vH * 0.15f, head.z - r1.z};
            const Vector3 q1 = {head.x + r1.x, head.y - vH * 0.15f, head.z + r1.z};
            const Vector3 q2 = {head.x + r1.x, head.y + vH * 0.85f, head.z + r1.z};
            const Vector3 q3 = {head.x - r1.x, head.y + vH * 0.85f, head.z - r1.z};
            Nature_AddTexturedBloom(&mesh, &cursor, q0, q1, q2, q3, f1, phase, petalColor, uvRect);

            const Vector3 k0 = {head.x - f1.x, head.y - vH * 0.15f, head.z - f1.z};
            const Vector3 k1 = {head.x + f1.x, head.y - vH * 0.15f, head.z + f1.z};
            const Vector3 k2 = {head.x + f1.x, head.y + vH * 0.85f, head.z + f1.z};
            const Vector3 k3 = {head.x - f1.x, head.y + vH * 0.85f, head.z - f1.z};
            Nature_AddTexturedBloom(&mesh, &cursor, k0, k1, k2, k3, r1, phase, petalColor, uvRect);

            Nature_AddFlowerCenterDome(&mesh, &cursor, head, headNormal, headRight, headForward, r * 0.22f, r * 0.10f, phase, effCenterColor);
        }
        else
        {
            const Color cBase = Nature_ScaleColor(petalColor, 0.68f);
            const Color cMid = petalColor;
            const Color cTip = Nature_ScaleColor(petalColor, 1.18f);

            switch (variant & 7)
            {
            case 0:
            case 4:
            case 7:
            {
                const bool isLotus = (variant == 0 || variant == 7);
                const PetalParams pOuter = {
                    .shape = isLotus ? PETAL_SHAPE_OVAL : PETAL_SHAPE_OBCORDATE,
                    .wMax = r * (isLotus ? 0.44f : 0.48f),
                    .length = r * 1.06f,
                    .exponent = isLotus ? 0.72f : 1.25f,
                    .notchDepth = isLotus ? 0.0f : (r * 0.16f),
                    .curveAmount = r * (isLotus ? 0.48f : 0.36f),
                    .twistAmount = 0.07f,
                };
                PetalEvalCache ecOuter;
                Nature_PreparePetalEvalCache(&pOuter, &ecOuter);
                for (int k = 0; k < 5; k++)
                {
                    float sinK, cosK;
                    Nature_FastSinCos((float)k * 1.256637f, &sinK, &cosK);
                    const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosK), Vector3Scale(headForward, sinK));
                    const Vector3 side = Vector3CrossProduct(headNormal, dir);
                    Nature_AddParametricPetalCached(&mesh, &cursor, head, headNormal, dir, side, &ecOuter,
                                                    phase, cBase, cMid, cTip);
                }
                const PetalParams pInner = {
                    .shape = isLotus ? PETAL_SHAPE_OVAL : PETAL_SHAPE_OBCORDATE,
                    .wMax = r * 0.38f,
                    .length = r * 0.80f,
                    .exponent = isLotus ? 0.68f : 1.15f,
                    .notchDepth = isLotus ? 0.0f : (r * 0.12f),
                    .curveAmount = r * (isLotus ? 0.64f : 0.52f),
                    .twistAmount = -0.09f,
                };
                PetalEvalCache ecInner;
                Nature_PreparePetalEvalCache(&pInner, &ecInner);
                const Color cInBase = Nature_LerpColor(effCenterColor, cBase, 0.65f);
                const Color cInMid = Nature_ScaleColor(cMid, 0.96f);
                for (int k = 0; k < 3; k++)
                {
                    float sinK, cosK;
                    Nature_FastSinCos(0.628318f + (float)k * 2.094395f, &sinK, &cosK);
                    const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosK), Vector3Scale(headForward, sinK));
                    const Vector3 side = Vector3CrossProduct(headNormal, dir);
                    Nature_AddParametricPetalCached(&mesh, &cursor, head, headNormal, dir, side, &ecInner,
                                                    phase, cInBase, cInMid, cTip);
                }
                Nature_AddFlowerCenterDome(&mesh, &cursor, head, headNormal, headRight, headForward, r * 0.28f, r * 0.16f, phase, effCenterColor);
                break;
            }
            case 1:
            {
                const PetalParams pDaisy = {
                    .shape = PETAL_SHAPE_OVAL,
                    .wMax = r * 0.36f,
                    .length = r * 1.18f,
                    .exponent = 0.52f,
                    .curveAmount = r * 0.22f,
                    .twistAmount = 0.03f,
                };
                PetalEvalCache ecDaisy;
                Nature_PreparePetalEvalCache(&pDaisy, &ecDaisy);
                for (int k = 0; k < 7; k++)
                {
                    float sinK, cosK;
                    Nature_FastSinCos((float)k * 0.8975979f, &sinK, &cosK);
                    const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosK), Vector3Scale(headForward, sinK));
                    const Vector3 side = Vector3CrossProduct(headNormal, dir);
                    Nature_AddParametricPetalCached(&mesh, &cursor, head, headNormal, dir, side, &ecDaisy,
                                                    phase, cBase, cMid, cTip);
                }
                Nature_AddFlowerCenterDome(&mesh, &cursor, head, headNormal, headRight, headForward, r * 0.35f, r * 0.15f, phase, effCenterColor);
                break;
            }
            case 2:
            {
                const PetalParams pSpider = {
                    .shape = PETAL_SHAPE_LANCEOLATE,
                    .wMax = r * 0.28f,
                    .length = r * 1.18f,
                    .tPeak = 0.26f,
                    .curveAmount = -r * 0.32f,
                    .twistAmount = 0.11f,
                };
                PetalEvalCache ecSpider;
                Nature_PreparePetalEvalCache(&pSpider, &ecSpider);
                for (int k = 0; k < 6; k++)
                {
                    float sinK, cosK;
                    Nature_FastSinCos((float)k * 1.04719755f, &sinK, &cosK);
                    const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosK), Vector3Scale(headForward, sinK));
                    const Vector3 side = Vector3CrossProduct(headNormal, dir);
                    Nature_AddParametricPetalCached(&mesh, &cursor, head, headNormal, dir, side, &ecSpider,
                                                    phase, cBase, cMid, cTip);
                }
                const Color stamenBase = cMid;
                const Color stamenTip = effCenterColor;
                const float stamenLen = r * 1.48f;
                const float stamenLift = r * 0.72f;
                for (int k = 0; k < 6; k++)
                {
                    float sinK, cosK;
                    Nature_FastSinCos(0.5235988f + (float)k * 1.04719755f, &sinK, &cosK);
                    const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosK), Vector3Scale(headForward, sinK));
                    const Vector3 side = Vector3Scale(Vector3CrossProduct(headNormal, dir), r * 0.055f);
                    const Vector3 sL = Vector3Subtract(head, side);
                    const Vector3 sR = Vector3Add(head, side);
                    const Vector3 sApex = Vector3Add(head, Vector3Add(Vector3Scale(dir, stamenLen), Vector3Scale(headNormal, stamenLift)));
                    const Vector3 nStamen = Nature_FastNormalize(Vector3Add(headNormal, Vector3Scale(dir, 0.45f)));
                    const int sIdx = cursor;
                    Nature_SetVertex(&mesh, cursor++, sL, nStamen, phase, 0.88f, stamenBase);
                    Nature_SetVertex(&mesh, cursor++, sR, nStamen, phase, 0.88f, stamenBase);
                    Nature_SetVertex(&mesh, cursor++, sApex, nStamen, phase, 1.00f, stamenTip);
                    Nature_SetUv2(&mesh, sIdx + 0, -0.8f, 0.2f);
                    Nature_SetUv2(&mesh, sIdx + 1, 0.8f, 0.2f);
                    Nature_SetUv2(&mesh, sIdx + 2, 0.0f, 1.0f);
                }
                const Vector3 c0 = Vector3Add(head, Vector3Scale(headRight, -r * 0.16f));
                const Vector3 c1 = Vector3Add(head, Vector3Scale(headRight, r * 0.16f));
                const Vector3 c2 = Vector3Add(head, Vector3Add(Vector3Scale(headForward, r * 0.16f), Vector3Scale(headNormal, r * 0.12f)));
                const Vector3 c3 = Vector3Add(head, Vector3Add(Vector3Scale(headForward, -r * 0.16f), Vector3Scale(headNormal, r * 0.12f)));
                Nature_SetVertex(&mesh, cursor++, c0, headNormal, phase, 0.92f, cBase);
                Nature_SetVertex(&mesh, cursor++, c1, headNormal, phase, 0.92f, cBase);
                Nature_SetVertex(&mesh, cursor++, c2, headNormal, phase, 0.96f, stamenTip);
                Nature_SetVertex(&mesh, cursor++, c0, headNormal, phase, 0.92f, cBase);
                Nature_SetVertex(&mesh, cursor++, c2, headNormal, phase, 0.96f, stamenTip);
                Nature_SetVertex(&mesh, cursor++, c3, headNormal, phase, 0.96f, stamenTip);
                break;
            }
            case 5:
            case 6:
            {
                const bool isBell = (variant == 5);
                const float spH = r * 2.1f;
                const float phaseSpiral = 0.48f;
                for (int k = 0; k < 3; k++)
                {
                    const float s = 0.24f + (float)k * 0.32f;
                    const Vector3 tierHead = Vector3Add(head, Vector3Scale(headNormal, spH * s));
                    const float bloomFactor = (s < 0.68f) ? 1.0f : fmaxf(0.48f, 1.0f - (s - 0.68f) * (1.0f / 0.35f));
                    const PetalParams pFloret = {
                        .shape = PETAL_SHAPE_OVAL,
                        .wMax = r * 0.28f * bloomFactor,
                        .length = r * 0.68f * bloomFactor,
                        .exponent = 1.05f,
                        .curveAmount = r * (isBell ? -0.22f : 0.26f) * bloomFactor,
                        .twistAmount = 0.04f,
                    };
                    PetalEvalCache ecFloret;
                    Nature_PreparePetalEvalCache(&pFloret, &ecFloret);
                    for (int j = 0; j < 2; j++)
                    {
                        float sinJ, cosJ;
                        Nature_FastSinCos((float)k * phaseSpiral + (float)j * PI, &sinJ, &cosJ);
                        const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosJ), Vector3Scale(headForward, sinJ));
                        const Vector3 side = Vector3CrossProduct(headNormal, dir);
                        Nature_AddParametricPetalCached(&mesh, &cursor, tierHead, headNormal, dir, side, &ecFloret,
                                                        phase, cBase, cMid, cTip);
                    }
                }
                const Vector3 tipApex = Vector3Add(head, Vector3Scale(headNormal, spH));
                Nature_AddFlowerCenterDome(&mesh, &cursor, tipApex, headNormal, headRight, headForward, r * 0.16f, r * 0.18f, phase, effCenterColor);
                break;
            }
            case 3:
            default:
            {
                const PetalParams pOrchid = {
                    .shape = PETAL_SHAPE_LANCEOLATE,
                    .wMax = r * 0.35f,
                    .length = r * 1.16f,
                    .tPeak = 0.30f,
                    .curveAmount = r * 0.38f,
                    .twistAmount = 0.06f,
                };
                PetalEvalCache ecOrchid;
                Nature_PreparePetalEvalCache(&pOrchid, &ecOrchid);
                for (int k = 0; k < 6; k++)
                {
                    float sinK, cosK;
                    Nature_FastSinCos((float)k * 1.04719755f, &sinK, &cosK);
                    const Vector3 dir = Vector3Add(Vector3Scale(headRight, cosK), Vector3Scale(headForward, sinK));
                    const Vector3 side = Vector3CrossProduct(headNormal, dir);
                    Nature_AddParametricPetalCached(&mesh, &cursor, head, headNormal, dir, side, &ecOrchid,
                                                    phase, cBase, cMid, cTip);
                }
                Nature_AddFlowerCenterDome(&mesh, &cursor, head, headNormal, headRight, headForward, r * 0.24f, r * 0.14f, phase, effCenterColor);
                break;
            }
            }
        }
    }

    if (!field.textured)
        (void)Nature_IndexBladeMesh(&mesh);

    field.model = Nature_ModelFromMesh(mesh, Nature_GetShader(true));
    if (field.model.meshCount < 1)
        return (MapFlowerField){0};

    field.farModel = Nature_BuildFlowerFarModel(placements, count, stemColor, field.textured,
                                                atlasColumns, atlasRows);
    field.farReady = (field.farModel.meshCount > 0);
    if (!Nature_UseLegacyCasterPath())
    {
        const Model *caster = (field.farReady && !field.textured) ? &field.farModel : &field.model;
        field.shadowBoundsReady = Nature_BuildCasterMeshBounds(caster, &field.shadowBounds);
    }
    if (quality >= GFX_MED)
        field.shadowModel = Nature_BuildFlowerShadowModel(placements, count);
    field.shadowReady = (field.shadowModel.meshCount > 0);
    field.alphaCutoff = (alphaCutoff > 0.0f) ? fminf(alphaCutoff, 0.9f) : 0.35f;
    field.boundsCenter = Vector3Scale(Vector3Add(boundsMin, boundsMax), 0.5f);
    field.boundsRadius = Vector3Distance(boundsMin, boundsMax) * 0.5f;
    field.drawDistance = 72.0f;
    field.lodDistance = 24.0f;
    field.shadowDistance = 16.0f;
    if (field.textured)
    {
        Texture2D petalTexture = MapLoadMippedTexture(petalTexturePath, TEXTURE_WRAP_CLAMP);
        if (field.model.materialCount > 0)
            field.model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = petalTexture;
        if (field.farReady && field.farModel.materialCount > 0)
            field.farModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = petalTexture;
    }
    field.ready = true;
    return field;
}

void MapProp_SetFlowerFieldDrawDistance(MapFlowerField *field, float drawDistance)
{
    if (!field)
        return;
    field->drawDistance = drawDistance;
}

void MapProp_SetFlowerFieldLod(MapFlowerField *field, float lodDistance, float shadowDistance)
{
    if (!field)
        return;
    field->lodDistance = lodDistance;
    field->shadowDistance = shadowDistance;
}

#define NATURE_FLOWER_BATCH_DRAW 1u
#define NATURE_FLOWER_BATCH_FAR 2u
#define NATURE_FLOWER_BATCH_SHADOW 4u
#define NATURE_FLOWER_BATCH_VERY_FAR 8u

static void Nature_SortFlowerFieldsFrontToBack(int *order, float *depth, int count)
{
    if (count <= 1)
        return;
    if (count <= 24)
    {
        for (int i = 1; i < count; i++)
        {
            const int keyIdx = order[i];
            const float keyDepth = depth[i];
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
        const int gap = gaps[g];
        for (int i = gap; i < count; i++)
        {
            const int keyIdx = order[i];
            const float keyDepth = depth[i];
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

void MapProp_DrawFlowerFieldBatch(MapFlowerField *fields, int fieldCount, Vector3 worldOffset,
                                  float time, Vector2 windDirection, float windStrength)
{
    if (!fields || fieldCount <= 0)
        return;

    static unsigned char *s_batchFlags = NULL;
    static int *s_batchOrder = NULL;
    static float *s_batchDepth = NULL;
    static int s_batchCapacity = 0;

    unsigned char localFlags[128];
    int localOrder[128];
    float localDepth[128];
    unsigned char *flags = localFlags;
    int *drawOrder = localOrder;
    float *drawDepth = localDepth;

    if (fieldCount > 128)
    {
        if (fieldCount > s_batchCapacity)
        {
            if ((size_t)fieldCount > (size_t)INT_MAX / sizeof(float) ||
                (size_t)fieldCount > (size_t)INT_MAX / sizeof(int))
                return;
            unsigned char *grownFlags = (unsigned char *)RL_REALLOC(s_batchFlags, (size_t)fieldCount);
            if (grownFlags)
                s_batchFlags = grownFlags;
            int *grownOrder = (int *)RL_REALLOC(s_batchOrder, (size_t)fieldCount * sizeof(int));
            if (grownOrder)
                s_batchOrder = grownOrder;
            float *grownDepth = (float *)RL_REALLOC(s_batchDepth, (size_t)fieldCount * sizeof(float));
            if (grownDepth)
                s_batchDepth = grownDepth;
            if (!grownFlags || !grownOrder || !grownDepth)
                return;
            s_batchCapacity = fieldCount;
        }
        flags = s_batchFlags;
        drawOrder = s_batchOrder;
        drawDepth = s_batchDepth;
    }

    Nature_RefreshFrustumCache();

    const GfxQuality quality = GfxQuality_Get();
    const float rangeScale = quality >= GFX_HIGH  ? 1.0f
                             : quality == GFX_MED ? 0.84f
                             : quality == GFX_LOW ? 0.68f
                                                  : 0.55f;
    const float lodScale = quality >= GFX_HIGH  ? 1.0f
                           : quality == GFX_MED ? 0.82f
                           : quality == GFX_LOW ? 0.58f
                                                : 0.45f;
    const float focalDx = camera.position.x - camera.target.x;
    const float focalDz = camera.position.z - camera.target.z;
    const float focalDistH = sqrtf(focalDx * focalDx + focalDz * focalDz);
    float zoomFactor = 1.0f;
    if (camera.projection != CAMERA_ORTHOGRAPHIC)
    {
        const float fovyRad = fmaxf(camera.fovy, 15.0f) * DEG2RAD;
        zoomFactor = 0.41421356f / tanf(fovyRad * 0.5f);
        if (zoomFactor < 0.8f)
            zoomFactor = 0.8f;
        if (zoomFactor > 2.5f)
            zoomFactor = 2.5f;
    }
    const float hysteresis = (quality >= GFX_HIGH) ? 1.25f : 2.0f;
    const NatureShadowMode shadowMode = Nature_GetShadowMode();
    const bool realShadowActive = (quality >= GFX_LOW) && EnvShadow_IsEnabled() &&
                                  (shadowMode != NATURE_SHADOW_PROJECTED_ONLY);
    const bool useProjectedShadows = !realShadowActive && (quality >= GFX_MED) &&
                                     (shadowMode != NATURE_SHADOW_REAL_ONLY);
    const float camX = camera.position.x;
    const float camY = camera.position.y;
    const float camZ = camera.position.z;

    int drawCount = 0;
    bool anyShadow = false;
    bool anyParametric = false;
    bool anyLegacy = false;

    for (int i = 0; i < fieldCount; i++)
    {
        MapFlowerField *field = &fields[i];
        flags[i] = 0;
        if (!field->ready)
            continue;
        s_natureRenderStats.flowerFieldsTested++;
        const Vector3 center = {
            field->boundsCenter.x + worldOffset.x,
            field->boundsCenter.y + worldOffset.y,
            field->boundsCenter.z + worldOffset.z};

        const float dx = camX - center.x;
        const float dy = camY - center.y;
        const float dz = camZ - center.z;
        const float distSqXZ = dx * dx + dz * dz;
        const float maxDrawDist = field->drawDistance * rangeScale + field->boundsRadius;
        if (field->drawDistance > 0.0f && distSqXZ > maxDrawDist * maxDrawDist)
        {
            s_natureRenderStats.flowerFieldsDistanceCulled++;
            continue;
        }
        if (!Nature_IsChunkVisibleFast(center, field->boundsRadius))
        {
            s_natureRenderStats.flowerFieldsFrustumCulled++;
            continue;
        }

        const bool needLodDist = (field->farReady && field->lodDistance > 0.0f);
        const bool needShadowDist = (field->shadowReady && useProjectedShadows && field->shadowDistance > 0.0f);
        const float visibleDistance = (needLodDist || needShadowDist)
                                          ? (sqrtf(distSqXZ) - field->boundsRadius)
                                          : 0.0f;
        float threshold = 0.0f;
        if (needLodDist)
        {
            const float hSeed = field->boundsCenter.x * 0.1031f + field->boundsCenter.z * 0.3183f;
            const float spatialHash = hSeed - floorf(hSeed);
            // Flower stem screen size depends on camera distance & FOV zoom, not focal target offset;
            // capping focal bias avoids rendering 200k+ sub-pixel 3D stems from high panoramic cameras.
            const float focalBias = fminf(focalDistH * 0.25f, 4.0f);
            threshold = focalBias + field->lodDistance * lodScale * zoomFactor + (spatialHash - 0.5f) * 3.0f;
            if (field->farLod)
            {
                if (visibleDistance < threshold - hysteresis)
                    field->farLod = false;
            }
            else if (visibleDistance > threshold + hysteresis)
            {
                field->farLod = true;
            }
        }
        else
        {
            field->farLod = false;
        }

        unsigned char f = NATURE_FLOWER_BATCH_DRAW;
        if (field->farReady && field->farLod)
        {
            f |= NATURE_FLOWER_BATCH_FAR;
            if (field->parametric && threshold > 0.0f && visibleDistance > threshold * 2.35f)
                f |= NATURE_FLOWER_BATCH_VERY_FAR;
        }

        if (field->parametric)
            anyParametric = true;
        else
            anyLegacy = true;

        if (field->shadowReady && useProjectedShadows)
        {
            const float maxContactDist = realShadowActive
                                             ? fminf(field->shadowDistance, 16.0f)
                                             : (field->shadowDistance * ((quality >= GFX_HIGH) ? 1.0f : 0.78f));
            if (field->shadowDistance <= 0.0f || visibleDistance <= maxContactDist)
            {
                f |= NATURE_FLOWER_BATCH_SHADOW;
                anyShadow = true;
            }
            else
            {
                s_natureRenderStats.flowerShadowDistanceCulled++;
            }
        }
        flags[i] = f;

        const int slot = drawCount++;
        drawOrder[slot] = i;
        drawDepth[slot] = distSqXZ + dy * dy;
    }
    if (drawCount <= 0)
        return;

    if (drawCount > 1)
        Nature_SortFlowerFieldsFrontToBack(drawOrder, drawDepth, drawCount);

    const Matrix worldTransform = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);

    if (anyShadow)
    {
        Shader shadowShader = FlowerShadow_GetShader();
        if (shadowShader.id != 0)
        {
            BeginShaderMode(shadowShader);
            Nature_UpdateProjectedShadowShader(shadowShader, realShadowActive);
            EndShaderMode();
            rlDisableDepthMask();
            BeginBlendMode(BLEND_MULTIPLIED);
            for (int d = 0; d < drawCount; d++)
            {
                const int i = drawOrder[d];
                if (!(flags[i] & NATURE_FLOWER_BATCH_SHADOW))
                    continue;
                const Model *sm = &fields[i].shadowModel;
                for (int sub = 0; sub < sm->meshCount; sub++)
                    DrawMesh(sm->meshes[sub], sm->materials[sm->meshMaterial[sub]], worldTransform);
                s_natureRenderStats.flowerShadowDraws++;
            }
            EndBlendMode();
            rlEnableDepthMask();
        }
    }

    if (anyParametric && s_flowerTemplatesReady)
    {
        int visSlot = 0;
        Shader shader = FlowerParametric_GetShaderEx(false, !VFXLight_HasActiveOrDebug(), &visSlot);
        if (shader.id != 0 && shader.locs && shader.id != rlGetShaderIdDefault())
        {
            Nature_BeginInstanceReceiver(shader);
            Nature_UpdateShader(shader, time, windDirection, windStrength,
                                false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
            rlDisableBackfaceCulling();

            const Matrix model = MatrixMultiply(worldTransform, rlGetMatrixTransform());
            const Matrix mvp = MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection());
            SetShaderValueMatrix(shader, shader.locs[SHADER_LOC_MATRIX_MVP], mvp);
            if (s_flowerWorldOffsetLoc[visSlot] >= 0)
                SetShaderValue(shader, s_flowerWorldOffsetLoc[visSlot], &worldOffset, SHADER_UNIFORM_VEC3);
            int spOverride = MapProp_GetFlowerSpeciesOverride();
            if (s_flowerSpeciesOverrideLoc[visSlot] >= 0)
                SetShaderValue(shader, s_flowerSpeciesOverrideLoc[visSlot], &spOverride, SHADER_UNIFORM_INT);
            int unit0 = 0;
            if (s_flowerInstanceTexLoc[visSlot] >= 0)
                SetShaderValue(shader, s_flowerInstanceTexLoc[visSlot], &unit0, SHADER_UNIFORM_INT);

            // Group draws by LOD (0 -> 1 -> 2) in front-to-back order: preserves Early-Z while
            // capping VAO switches at <= 3 and coalescing contiguous shared-atlas runs into 1 draw call.
            int activeStride = -1;
            unsigned int activeTexId = 0;
            for (int targetLod = 0; targetLod < FLOWER_PARAMETRIC_LODS; targetLod++)
            {
                bool vaoBound = false;
                const FlowerParametricTemplate *tmpl = &s_flowerTemplates[targetLod];

                unsigned int runTexId = 0;
                int runStride = 1;
                int runBaseOffset = 0;
                int runInstances = 0;

                for (int d = 0; d < drawCount; d++)
                {
                    const int i = drawOrder[d];
                    const MapFlowerField *field = &fields[i];
                    if (!field->parametric || field->instanceCount <= 0 || field->instanceTexture.id == 0)
                        continue;

                    int lod = 0;
                    int stride = (quality >= GFX_MED) ? 1 : 2;
                    if (flags[i] & NATURE_FLOWER_BATCH_VERY_FAR)
                    {
                        lod = 2;
                        stride = 2;
                    }
                    else if (flags[i] & NATURE_FLOWER_BATCH_FAR)
                    {
                        lod = (quality >= GFX_MED) ? 1 : 2;
                        stride = (quality >= GFX_MED) ? 1 : 2;
                    }
                    if (lod != targetLod)
                        continue;

                    const int instances = (stride > 1) ? (1 + (field->instanceCount - 1) / stride) : field->instanceCount;
                    if (instances <= 0)
                        continue;

                    // Also merge decimated slices only when the next start
                    // preserves the exact sampling phase (odd lengths may not).
                    if (runInstances > 0 &&
                        stride == runStride && field->instanceTexture.id == runTexId &&
                        (int64_t)field->instanceOffset == (int64_t)runBaseOffset + (int64_t)runInstances * stride &&
                        instances <= INT_MAX - runInstances)
                    {
                        runInstances += instances;
                        continue;
                    }

                    if (runInstances > 0)
                    {
                        if (!vaoBound)
                        {
                            rlEnableVertexArray(tmpl->vao);
                            vaoBound = true;
                        }
                        if (activeStride != runStride && s_flowerLodStrideLoc[visSlot] >= 0)
                        {
                            SetShaderValue(shader, s_flowerLodStrideLoc[visSlot], &runStride, SHADER_UNIFORM_INT);
                            activeStride = runStride;
                        }
                        if (s_flowerBaseOffsetLoc[visSlot] >= 0)
                            SetShaderValue(shader, s_flowerBaseOffsetLoc[visSlot], &runBaseOffset, SHADER_UNIFORM_INT);
                        if (activeTexId != runTexId)
                        {
                            rlActiveTextureSlot(0);
                            rlEnableTexture(runTexId);
                            activeTexId = runTexId;
                        }
                        rlDrawVertexArrayElementsInstanced(0, tmpl->indexCount, NULL, runInstances);
                        s_natureRenderStats.flowerDraws++;
                        if (targetLod > 0)
                            s_natureRenderStats.flowerFarDraws++;
                        else
                            s_natureRenderStats.flowerNearDraws++;
                    }

                    runTexId = field->instanceTexture.id;
                    runStride = stride;
                    runBaseOffset = field->instanceOffset;
                    runInstances = instances;
                }

                if (runInstances > 0)
                {
                    if (!vaoBound)
                    {
                        rlEnableVertexArray(tmpl->vao);
                        vaoBound = true;
                    }
                    if (activeStride != runStride && s_flowerLodStrideLoc[visSlot] >= 0)
                    {
                        SetShaderValue(shader, s_flowerLodStrideLoc[visSlot], &runStride, SHADER_UNIFORM_INT);
                        activeStride = runStride;
                    }
                    if (s_flowerBaseOffsetLoc[visSlot] >= 0)
                        SetShaderValue(shader, s_flowerBaseOffsetLoc[visSlot], &runBaseOffset, SHADER_UNIFORM_INT);
                    if (activeTexId != runTexId)
                    {
                        rlActiveTextureSlot(0);
                        rlEnableTexture(runTexId);
                        activeTexId = runTexId;
                    }
                    rlDrawVertexArrayElementsInstanced(0, tmpl->indexCount, NULL, runInstances);
                    s_natureRenderStats.flowerDraws++;
                    if (targetLod > 0)
                        s_natureRenderStats.flowerFarDraws++;
                    else
                        s_natureRenderStats.flowerNearDraws++;
                }

                if (vaoBound)
                    rlDisableVertexArray();
            }
            if (activeTexId != 0)
            {
                rlActiveTextureSlot(0);
                rlDisableTexture();
            }
            Nature_EndWindReceiverShader();
            rlEnableBackfaceCulling();
        }
    }

    if (anyLegacy)
    {
        Shader shader = Nature_GetShader(true);
        if (shader.id != 0)
        {
            bool groupOpen = false;
            bool groupTextured = false;
            float groupAlpha = 0.0f;
            for (int d = 0; d < drawCount; d++)
            {
                const int i = drawOrder[d];
                const MapFlowerField *field = &fields[i];
                if (field->parametric)
                    continue;
                if (!groupOpen || field->textured != groupTextured || field->alphaCutoff != groupAlpha)
                {
                    if (groupOpen)
                        Nature_EndWindReceiverShader();
                    Nature_BeginWindReceiverShader(shader);
                    Nature_UpdateShader(shader, time, windDirection, windStrength,
                                        field->textured, field->alphaCutoff,
                                        NATURE_WIND_RESPONSE_FLOWER);
                    if (!groupOpen)
                        rlDisableBackfaceCulling();
                    groupOpen = true;
                    groupTextured = field->textured;
                    groupAlpha = field->alphaCutoff;
                }
                const bool useFarModel = (flags[i] & NATURE_FLOWER_BATCH_FAR) != 0;
                const Model *fm = useFarModel ? &field->farModel : &field->model;
                Nature_DrawReceiverModel(fm, shader, worldTransform);
                s_natureRenderStats.flowerDraws++;
                if (useFarModel)
                    s_natureRenderStats.flowerFarDraws++;
                else
                    s_natureRenderStats.flowerNearDraws++;
            }
            if (groupOpen)
            {
                Nature_EndWindReceiverShader();
                rlEnableBackfaceCulling();
            }
        }
    }
}

void MapProp_DrawFlowerField(MapFlowerField *field, Vector3 worldOffset, float time,
                             Vector2 windDirection, float windStrength)
{
    MapProp_DrawFlowerFieldBatch(field, 1, worldOffset, time, windDirection, windStrength);
}

// Batched Shadow Caster: frustum + distance culling, reduced LOD/density on mobile.
void MapProp_DrawFlowerFieldShadowCasterBatch(MapFlowerField *fields, int fieldCount,
                                              Vector3 worldOffset, float time,
                                              Vector2 windDirection, float windStrength)
{
    const GfxQuality quality = GfxQuality_Get();
    if (!fields || fieldCount <= 0 || quality < GFX_MED ||
        Nature_GetShadowMode() == NATURE_SHADOW_PROJECTED_ONLY ||
        !Nature_ShadowCasterTypeEnabled(true))
        return;

    const Vector3 sunDir = Nature_FastNormalize(Environment_GetSunDirection());
    if (fabsf(sunDir.y) > 0.98f)
        return;

    const bool legacy = Nature_UseLegacyCasterPath();
    const bool filterActive = Nature_ShadowCasterFilterActive();
    if (legacy && !filterActive)
        Nature_RefreshFrustumCache();
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    const MapPropViewFrustum lightFrustum = (legacy || filterActive) ? (MapPropViewFrustum){0}
        : Nature_CasterFrustum(lightVP);
    const float parametricBend = kNatureInteractionMaxBend * 0.85f;
    const float expandedBend = kNatureInteractionMaxBend * Nature_GetWindResponse(NATURE_WIND_RESPONSE_FLOWER).w;
    const float expandedDrop = expandedBend * expandedBend / (0.15f * 3.6f);
    const float expandedSeismic = (legacy || filterActive) ? 0.0f : Nature_CasterSeismicAmplitude();
    Vector3 shadowFocus = {0};
    float halfExtent = 0.0f;
    EnvShadow_GetActiveCaptureBounds(&shadowFocus, &halfExtent);
    const float extent = fmaxf(halfExtent, 8.0f);
    const float groundRadius = extent / fmaxf(fabsf(sunDir.y), 0.32f);
    const float qualityDistScale = (quality >= GFX_HIGH) ? 1.0f : 0.68f;
    const Vector3 shadowSweepOffset = {sunDir.x * 1.8f, 0.0f, sunDir.z * 1.8f};

    if (s_flowerTemplatesReady)
    {
        bool paramBound = false;
        Shader paramShd = {0};
        const int shadowLod = (quality >= GFX_HIGH) ? 0 : 2;
        int shadowStride = (quality >= GFX_HIGH) ? 1 : 3;
        unsigned int activeTexId = 0;

        for (int i = 0; i < fieldCount; i++)
        {
            const MapFlowerField *field = &fields[i];
            if (!field->ready || !field->parametric || field->instanceCount <= 0 || field->instanceTexture.id == 0)
                continue;
            const Vector3 center = Vector3Add(field->boundsCenter, worldOffset);
            if (!filterActive)
            {
                const float dx = center.x - shadowFocus.x;
                const float dz = center.z - shadowFocus.z;
                const float distSq = dx * dx + dz * dz;
                if (field->shadowDistance > 0.0f)
                {
                    const float maxDist = field->shadowDistance * qualityDistScale + field->boundsRadius + 2.0f;
                    if (distSq > maxDist * maxDist)
                        continue;
                }
                const float covLimit = groundRadius + field->boundsRadius * 1.12f + 2.0f;
                if (distSq > covLimit * covLimit)
                    continue;
                if (legacy)
                {
                    const Vector3 sweptCenter = Vector3Add(center, shadowSweepOffset);
                    if (!Nature_IsChunkVisibleFast(sweptCenter, field->boundsRadius + 4.0f))
                        continue;
                }
                else if (field->shadowBoundsReady && Nature_CasterCullsBox(&lightFrustum, field->shadowBounds,
                                                                           worldOffset, parametricBend, 0.0f, 0.0f))
                    continue;
            }

            if (!paramBound)
            {
                paramShd = FlowerParametric_GetShader(true);
                if (!paramShd.locs || paramShd.id == 0 || paramShd.id == rlGetShaderIdDefault())
                    break;
                Nature_BeginInstanceReceiver(paramShd);
                Nature_UpdateShadowShader(paramShd, time, windDirection, windStrength,
                                          false, 0.0f, NATURE_WIND_RESPONSE_FLOWER);
                const Matrix model = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);
                const Matrix mvp = MatrixMultiply(model, lightVP);
                SetShaderValueMatrix(paramShd, paramShd.locs[SHADER_LOC_MATRIX_MVP], mvp);
                if (s_flowerWorldOffsetLoc[2] >= 0)
                    SetShaderValue(paramShd, s_flowerWorldOffsetLoc[2], &worldOffset, SHADER_UNIFORM_VEC3);
                int spOverride = MapProp_GetFlowerSpeciesOverride();
                if (s_flowerSpeciesOverrideLoc[2] >= 0)
                    SetShaderValue(paramShd, s_flowerSpeciesOverrideLoc[2], &spOverride, SHADER_UNIFORM_INT);
                if (s_flowerLodStrideLoc[2] >= 0)
                    SetShaderValue(paramShd, s_flowerLodStrideLoc[2], &shadowStride, SHADER_UNIFORM_INT);
                int unit0 = 0;
                if (s_flowerInstanceTexLoc[2] >= 0)
                    SetShaderValue(paramShd, s_flowerInstanceTexLoc[2], &unit0, SHADER_UNIFORM_INT);
                rlDisableBackfaceCulling();
                rlEnableVertexArray(s_flowerTemplates[shadowLod].vao);
                paramBound = true;
            }

            const int instances = (1 + (field->instanceCount - 1) / shadowStride);
            if (instances <= 0)
                continue;
            if (s_flowerBaseOffsetLoc[2] >= 0)
                SetShaderValue(paramShd, s_flowerBaseOffsetLoc[2], &field->instanceOffset, SHADER_UNIFORM_INT);
            if (activeTexId != field->instanceTexture.id)
            {
                rlActiveTextureSlot(0);
                rlEnableTexture(field->instanceTexture.id);
                activeTexId = field->instanceTexture.id;
            }
            rlDrawVertexArrayElementsInstanced(0, s_flowerTemplates[shadowLod].indexCount, NULL, instances);
            s_natureRenderStats.flowerShadowDraws++;
        }
        if (paramBound)
        {
            rlDisableVertexArray();
            if (activeTexId != 0)
            {
                rlActiveTextureSlot(0);
                rlDisableTexture();
            }
            Nature_EndWindReceiverShader();
            rlEnableBackfaceCulling();
        }
    }

    Shader shader = NatureShadow_GetShader();
    if (shader.id == 0)
        return;

    bool shaderBound = false;
    bool lastTextured = false;
    float lastAlpha = -1.0f;
    const Matrix worldTransform = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);

    for (int i = 0; i < fieldCount; i++)
    {
        const MapFlowerField *field = &fields[i];
        if (!field->ready || field->parametric)
            continue;
        const Vector3 center = Vector3Add(field->boundsCenter, worldOffset);
        if (!filterActive)
        {
            const float dx = center.x - shadowFocus.x;
            const float dz = center.z - shadowFocus.z;
            const float distSq = dx * dx + dz * dz;
            if (field->shadowDistance > 0.0f)
            {
                const float maxDist = field->shadowDistance * qualityDistScale + field->boundsRadius + 2.0f;
                if (distSq > maxDist * maxDist)
                    continue;
            }
            const float covLimit = groundRadius + field->boundsRadius * 1.12f + 2.0f;
            if (distSq > covLimit * covLimit)
                continue;
            if (legacy)
            {
                const Vector3 sweptCenter = Vector3Add(center, shadowSweepOffset);
                if (!Nature_IsChunkVisibleFast(sweptCenter, field->boundsRadius + 4.0f))
                    continue;
            }
            else if (field->shadowBoundsReady && Nature_CasterCullsBox(&lightFrustum, field->shadowBounds,
                                                                       worldOffset, expandedBend,
                                                                       expandedDrop + 0.12f * expandedSeismic,
                                                                       1.92f * expandedSeismic))
                continue;
        }

        if (!shaderBound || field->textured != lastTextured || field->alphaCutoff != lastAlpha)
        {
            if (shaderBound)
                Nature_EndWindReceiverShader();
            Nature_BeginWindReceiverShader(shader);
            Nature_UpdateShadowShader(shader, time, windDirection, windStrength,
                                      field->textured, field->alphaCutoff,
                                      NATURE_WIND_RESPONSE_FLOWER);
            if (!shaderBound)
                rlDisableBackfaceCulling();
            shaderBound = true;
            lastTextured = field->textured;
            lastAlpha = field->alphaCutoff;
        }

        const Model *castModel = (field->farReady && !field->textured)
                                     ? &field->farModel
                                     : &field->model;
        for (int sub = 0; sub < castModel->meshCount; sub++)
        {
            Material mat = castModel->materials[castModel->meshMaterial[sub]];
            mat.shader = shader;
            DrawMesh(castModel->meshes[sub], mat, worldTransform);
        }
        s_natureRenderStats.flowerShadowDraws++;
    }

    if (shaderBound)
    {
        Nature_EndWindReceiverShader();
        rlEnableBackfaceCulling();
    }
}

void MapProp_DrawFlowerFieldShadowCaster(MapFlowerField *field, Vector3 worldOffset,
                                         float time, Vector2 windDirection, float windStrength)
{
    MapProp_DrawFlowerFieldShadowCasterBatch(field, 1, worldOffset, time, windDirection, windStrength);
}

void MapProp_UnloadFlowerField(MapFlowerField *field)
{
    if (!field || !field->ready)
        return;
    if (field->instanceTexture.id != 0 && field->ownsInstanceTexture)
        UnloadTexture(field->instanceTexture);
    field->instanceTexture = (Texture2D){0};
    field->ownsInstanceTexture = false;
    field->instanceOffset = 0;
    if (!field->parametric)
    {
        if (field->shadowReady)
            UnloadModel(field->shadowModel);
        if (field->farReady)
            UnloadModel(field->farModel);
        UnloadModel(field->model);
    }
    field->model = (Model){0};
    field->farModel = (Model){0};
    field->shadowModel = (Model){0};
    field->parametric = false;
    field->instanceCount = 0;
    field->farReady = false;
    field->farLod = false;
    field->shadowReady = false;
    field->boundsRadius = 0.0f;
    field->ready = false;
}
