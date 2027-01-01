// Shared indexed tuft templates and immutable per-blade authoring data.
// Included after Nature_DescribeMeadowBlade; only compact IDs upload per frame.
#include <limits.h>
#include "maps/toolkit/map_props_meadow_atlas.inl"

#define NATURE_PARAMETRIC_LODS 4
// Band 3 is a second near mesh in the indirect list. Template 3 stays shadow-only.
#define NATURE_CURVE_BAND 3
#define NATURE_CURVE_TEMPLATE 4
#define NATURE_PARAMETER_COLUMNS 5
#define NATURE_PARAMETER_ROW_BLADES 256
#define NATURE_PARAMETER_MAX_ROWS 8192
#define NATURE_TEMPLATE_MAX_VERTICES 230
#define NATURE_TEMPLATE_MAX_INDICES 330
#define NATURE_LOD_NEAR_BLEND_HALF_WIDTH 3.2f
#define NATURE_LOD_FAR_BLEND_HALF_WIDTH 6.5f
#define NATURE_VISIBLE_ID_ROW_TEXELS 256
// Keep in sync with meadow_cull.comp's local_size_x.
#define NATURE_GPU_CULL_GROUP_SIZE 64
// Two float lanes per atlas ID precede the compact ID lists in meadow_cull.comp.
#define NATURE_GPU_TUFT_WORDS 2
// Smooth 7cm camera movement threshold prevents visible 15cm LOD popping steps while walking
#define NATURE_CAMERA_EPSILON_SQ 0.0049f
#define NATURE_CAMERA_FORWARD_COS_EPSILON 0.99985f

typedef struct
{
    unsigned int vao, vertices, indices;
    int indexCount, vertexCount, blades, segments;
} NatureTuftTemplate;

typedef struct
{
    int offset[NATURE_PARAMETRIC_LODS];
    int count;
    int tuftOffset;
    int visibleOffset[3], visibleCount[3];
    Vector2 minimum;
} NatureTuftRange;

typedef struct
{
    Texture2D parameters;
    int parameterColumns;
    Texture2D visibleIds;
    NatureTuftTemplate templates[NATURE_PARAMETRIC_LODS + 1];
    NatureTuftRange *ranges;
    int rangeCapacity;
    bool shadow;
    bool canonical, compact;
    bool nearFirst;
    bool traceEnabled;
    int *drawOrder;
    float *drawDepth;
    float *chunkDistCache;
    int drawCount;
    // Compact submissions pack ids lod-major in front-to-back chunk drawOrder
    int bandBase[4], bandCount[4];
    float fullCurveDistance;
    int canonicalBlades, tuftCount, idPixelCount;
    Vector3 *roots;
    float *ranks, *idFloats, *idPixels;
    float *macroScaleSq; // Cached (1 + macroNoise * 0.14)^2 per tuft for zero-trig PrepareVisible
    Vector3 cachedMacroOffset;
    bool macroScaleValid;
    unsigned char *visibleLods;
    unsigned int visibleFrames;
    bool prepared;
    Camera3D preparedCamera;
    Vector3 preparedForward;
    Vector3 preparedOffset;
    Vector4 preparedBands;
    int preparedWidth, preparedHeight, preparedQuality;
    float preparedDrawDistance;

    // M1: GPU compute frustum/LOD culling + indirect draw
    unsigned int tuftBoundsSsbo;
    unsigned int visibleIdsSsbo;
    unsigned int indirectSsbo;
    int gpuBlockCulling;
    bool gpuCullReady;
    bool profileSampled;
    Vector4 gpuRootMinReach, gpuRootMax;
} NatureParametricMeadow;

extern void rlvkDrawVertexArrayElementsIndirect(unsigned int indirectSsboId, unsigned int offsetBytes) __attribute__((weak));
extern void rlvkShaderBuffersPrepareWrite(const unsigned int *ids, unsigned int count) __attribute__((weak));

typedef struct
{
    float lodScale, zoomFactor, lodDistance, drawDistance;
    Vector4 bands;
} NatureMeadowView;

static NatureMeadowView NatureParametric_View(const MapMeadowSurface *meadow)
{
    const int quality = GfxQuality_Get();
#ifdef __ANDROID__
    const float rangeScale = quality >= GFX_ULTRA  ? 1.0f
                             : quality >= GFX_HIGH ? 0.85f
                             : quality == GFX_MED  ? 0.62f
                             : quality == GFX_LOW  ? 0.52f
                                                   : 0.45f;
    const float lodScale = quality >= GFX_HIGH  ? 0.90f
                           : quality == GFX_MED ? 0.70f
                                                : 0.60f;
#else
    const float rangeScale = quality >= GFX_HIGH  ? 1.0f
                             : quality == GFX_MED ? 0.95f
                             : quality == GFX_LOW ? 0.88f
                                                  : 0.78f;
    const float lodScale = quality >= GFX_HIGH  ? 1.0f
                           : quality == GFX_MED ? 0.85f
                                                : 0.72f;
#endif

    const float dx = camera.position.x - camera.target.x;
    const float dz = camera.position.z - camera.target.z;
    const float focalDistanceXZ = sqrtf(dx * dx + dz * dz);

    const float fovy = fmaxf(camera.fovy, 15.0f) * DEG2RAD;
    // Orthographic fovy is a world-space height, not an angle.
    float zoom = camera.projection == CAMERA_ORTHOGRAPHIC ? 1.0f : 0.41421356f / tanf(fovy * 0.5f);
    zoom = fminf(fmaxf(zoom, 0.8f), 2.5f);

    const float lodZoom = (zoom > 1.0f) ? sqrtf(zoom) : zoom;
    const float scale = lodScale * lodZoom;
    const float focalOffset = focalDistanceXZ * 0.95f;
    // Per-meadow opt-in (MapMeadowStyle.noFocalLod); env overrides globally:
    // WUXING_MEADOW_FOCAL_LOD=0 disables focal LOD offset everywhere, =1 forces
    // it on. Default (unset) keeps the focal-coupled bands for existing maps.
    static int s_focalEnv = -1; // -1 unset, 0 force off, 1 force on
    if (s_focalEnv < 0)
    {
        const char *focalEnv = getenv("WUXING_MEADOW_FOCAL_LOD");
        s_focalEnv = (focalEnv && strcmp(focalEnv, "0") == 0) ? 0
                   : (focalEnv && strcmp(focalEnv, "1") == 0) ? 1 : -1;
        if (s_focalEnv < 0) s_focalEnv = 2; // resolved: style decides
    }
    const bool useFocalLod = (s_focalEnv == 1) || (s_focalEnv == 2 && !meadow->noFocalLod);
    const float lodFocalOffset = useFocalLod ? focalOffset : 0.0f;
    const float drawFocalOffset = useFocalLod ? focalOffset : fminf(focalOffset * 0.45f, 24.0f);

    NatureMeadowView view;
    view.lodScale = lodScale;
    view.zoomFactor = zoom;
    view.lodDistance = lodFocalOffset + meadow->lodDistance * scale;
    view.drawDistance = (meadow->drawDistance > 0.0f)
                            ? (drawFocalOffset + meadow->drawDistance * rangeScale * fminf(zoom, 1.20f))
                            : 0.0f;

    const float rawMidDist = (meadow->midLodDistance > 0.0f)
                                 ? meadow->midLodDistance
                                 : (meadow->lodDistance > 12.0f ? meadow->lodDistance * 0.48f : 0.0f);
    const float midDist = (rawMidDist > 0.0f) ? (lodFocalOffset + rawMidDist * scale) : 0.0f;
    float nearBlend = NATURE_LOD_NEAR_BLEND_HALF_WIDTH * scale;
    float farBlend = NATURE_LOD_FAR_BLEND_HALF_WIDTH * scale;
    if (midDist > 0.0f && view.lodDistance > midDist)
    {
        const float maxHalfSpan = (view.lodDistance - midDist) * 0.45f;
        nearBlend = fminf(nearBlend, fminf(midDist * 0.45f, maxHalfSpan));
        farBlend = fminf(farBlend, maxHalfSpan);
    }

    view.bands = (Vector4){midDist, view.lodDistance, nearBlend, farBlend};
    static int s_lockLodEnv = -2;
    if (s_lockLodEnv == -2)
    {
        const char *lockEnv = getenv("WUXING_DEBUG_LOCK_GRASS_LOD");
        s_lockLodEnv = (lockEnv && lockEnv[0] >= '0' && lockEnv[0] <= '2' && lockEnv[1] == '\0')
                           ? (lockEnv[0] - '0') : -1;
    }
    if (s_lockLodEnv == 0)
        view.bands = (Vector4){1.0e6f, 1.0e6f, 0.0f, 0.0f};
    else if (s_lockLodEnv == 1)
        view.bands = (Vector4){0.001f, 1.0e6f, 0.0f, 0.0f};
    else if (s_lockLodEnv == 2)
        view.bands = (Vector4){0.001f, 0.001f, 0.0f, 0.0f};
    return view;
}

static inline bool NatureParametric_SameVector(Vector3 a, Vector3 b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return (dx * dx + dy * dy + dz * dz) <= NATURE_CAMERA_EPSILON_SQ;
}

static inline Vector3 NatureParametric_CameraForward(void)
{
    const Vector3 d = Vector3Subtract(camera.target, camera.position);
    const float lenSq = d.x * d.x + d.y * d.y + d.z * d.z;
    if (!(lenSq > 1e-6f))
        return (Vector3){0.0f, 0.0f, 1.0f};
    return Vector3Scale(d, 1.0f / sqrtf(lenSq));
}

static bool NatureParametric_IsPrepared(const MapMeadowSurface *meadow, Vector3 offset, Vector4 bands)
{
    const NatureParametricMeadow *data = meadow->parametric;
    if (!data || !data->prepared)
        return false;
    if (!NatureParametric_SameVector(data->preparedCamera.position, camera.position) ||
        !NatureParametric_SameVector(data->preparedCamera.target, camera.target) ||
        !NatureParametric_SameVector(data->preparedCamera.up, camera.up) ||
        data->preparedOffset.x != offset.x || data->preparedOffset.y != offset.y ||
        data->preparedOffset.z != offset.z ||
        fabsf(data->preparedCamera.fovy - camera.fovy) > 0.02f ||
        data->preparedCamera.projection != camera.projection ||
        fabsf(data->preparedBands.x - bands.x) > 0.02f ||
        fabsf(data->preparedBands.y - bands.y) > 0.02f ||
        fabsf(data->preparedBands.z - bands.z) > 0.02f ||
        fabsf(data->preparedBands.w - bands.w) > 0.02f ||
        data->preparedQuality != GfxQuality_Get() ||
        fabsf(data->preparedDrawDistance - meadow->drawDistance) > 0.02f)
    {
        return false;
    }
    const Vector3 curForward = NatureParametric_CameraForward();
    const float forwardDot = data->preparedForward.x * curForward.x +
                             data->preparedForward.y * curForward.y +
                             data->preparedForward.z * curForward.z;
    if (forwardDot < NATURE_CAMERA_FORWARD_COS_EPSILON)
        return false;
    return data->preparedWidth == GetScreenWidth() &&
           data->preparedHeight == GetScreenHeight();
}

static Shader s_natureParametricShader = {0};
static Shader s_natureParametricShadowShader = {0};
static Shader s_natureParametricVisibleVariants[4] = {0};
static unsigned int s_natureParametricShaderId[2] = {0, 0};
static int s_natureParameterLoc[2] = {-1, -1};
static int s_natureParameterColumnsLoc[2] = {-1, -1};
static int s_natureBladeOffsetLoc[2] = {-1, -1};
static int s_natureBladeCountLoc[2] = {-1, -1};
static int s_natureReceiverSamplerLoc[2][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}};
static int s_natureTuftLodBandsLoc = -1, s_natureTuftLodLevelLoc = -1;
static int s_natureTuftLodCameraLoc = -1;
static int s_natureTuftFadeRangeLoc = -1;
static int s_natureCanonicalBladesLoc[2] = {-1, -1};
static int s_natureCanonicalLoc[2] = {-1, -1};
static int s_natureGeometryLodLoc[2] = {-1, -1};
static int s_natureTuftOffsetLoc[2] = {-1, -1};
static int s_natureCompactLoc[2] = {-1, -1};
static int s_natureVisibleIdsLoc = -1;
static int s_natureVisibleOffsetLoc = -1;
static int s_natureGpuIndirectLoc = -1;

static unsigned int s_meadowCullProg = 0;
static int s_cullTuftCountLoc = -1;
static int s_cullBandStrideLoc = -1;
static int s_cullLodCamLoc = -1;
static int s_cullWorldOffsetLoc = -1;
static int s_cullLodBandsLoc = -1;
static int s_cullDrawDistSqLoc = -1;
static int s_cullFadeStartSqLoc = -1;
static int s_cullFrustumLoc = -1;
static int s_cullBlockCullingLoc = -1;
static int s_cullCurveRangeLoc = -1;
static bool s_meadowCullTried = false;
static int s_natureWorldOffsetLoc[2] = {-1, -1};
static int s_natureWindFieldDetailLoc[2] = {-1, -1};
static int s_natureWindWaveLoc[2] = {-1, -1};
static int s_natureWindWaveEnabledLoc[2] = {-1, -1};

static void NatureParametric_PopulatePassLocs(int pass, Shader *shader);

// Cache trạng thái batch parametric trong mỗi lượt vẽ để tránh upload lại MVP, Texture & VAO cho từng chunk
static const NatureParametricMeadow *s_activeParametricMeadow = NULL;
static int s_activeParametricPass = -1;
static int s_activeParametricLod = -1;
static int s_activeParametricCompact = -1;
static bool s_activeParametricIdsBound = false;
static unsigned int s_activeParametricVao = 0;
static Vector3 s_activeParametricOffset = {0};

static float NatureParametric_Rank(Vector3 root)
{
    uint32_t x, z;
    memcpy(&x, &root.x, sizeof(x));
    memcpy(&z, &root.z, sizeof(z));
    const float hashRank = Nature_Hash01((unsigned int)((x * 0x8da6b343u) ^ (z * 0xd8163841u)));

    const float dotCoord = 0.06711056f * root.x + 0.00583715f * root.z;
    const float fracInner = dotCoord - floorf(dotCoord);
    const float rawIgn = 52.9829189f * fracInner;
    const float ign = rawIgn - floorf(rawIgn);

    const float combined = hashRank * 0.65f + ign * 0.35f;
    return combined - floorf(combined);
}

static inline float NatureParametric_Smoothstep(float low, float high, float value)
{
    const float span = high - low;
    if (!(span > 1e-5f))
        return value >= high ? 1.0f : 0.0f;
    float t = (value - low) / span;
    t = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
    return t * t * (3.0f - 2.0f * t);
}

static inline float NatureParametric_SmoothstepInv(float low, float invSpan, float value)
{
    float t = (value - low) * invSpan;
    t = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
    return t * t * (3.0f - 2.0f * t);
}

static inline int NatureParametric_SelectLod(Vector3 root, float rank, Vector3 cameraPos, Vector4 bands)
{
    const float dx = root.x - cameraPos.x, dy = root.y - cameraPos.y, dz = root.z - cameraPos.z;
    const float d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (bands.y <= 0.0f)
        return 0;
    const float farWeight = NatureParametric_Smoothstep(bands.y - bands.w, bands.y + bands.w, d);
    if (rank < farWeight)
        return 2;
    const float midWeight = (bands.x > 0.0f)
                                ? NatureParametric_Smoothstep(bands.x - bands.z, bands.x + bands.z, d)
                                : 0.0f;
    return rank < midWeight ? 1 : 0;
}

static inline int NatureParametric_SelectLodFast(float d2, float rank, bool hasMidBand,
                                                 float nearMinSq, float farMinSq, float farMaxSq,
                                                 float midInnerMinSq, float midInnerMaxSq,
                                                 float midLow, float invMidSpan,
                                                 float farLow, float invFarSpan)
{
    if (d2 <= nearMinSq)
        return 0;
    if (d2 >= farMaxSq)
        return 2;
    if (midInnerMaxSq > midInnerMinSq && d2 >= midInnerMinSq && d2 <= midInnerMaxSq)
        return 1;

    const float d = sqrtf(d2);
    if (d2 > farMinSq)
    {
        const float farWeight = (invFarSpan > 0.0f)
                                    ? NatureParametric_SmoothstepInv(farLow, invFarSpan, d)
                                    : (d >= farLow ? 1.0f : 0.0f);
        if (rank < farWeight)
            return 2;
    }
    if (!hasMidBand)
        return 0;
    if (midInnerMinSq > 0.0f && d2 >= midInnerMinSq)
        return 1;
    const float midWeight = (invMidSpan > 0.0f)
                                ? NatureParametric_SmoothstepInv(midLow, invMidSpan, d)
                                : (d >= midLow ? 1.0f : 0.0f);
    return rank < midWeight ? 1 : 0;
}

static bool NatureParametric_LodIntersectsSphere(int lod, float nearest, float farthest, Vector4 bands)
{
    if (bands.y <= 0.0f)
        return lod == 0;
    if (lod == 0)
        return nearest <= (bands.x > 0.0f ? bands.x + bands.z : bands.y + bands.w);
    if (lod == 1)
        return bands.x > 0.0f && farthest >= bands.x - bands.z && nearest <= bands.y + bands.w;
    return lod == 2 && farthest >= bands.y - bands.w;
}

static void NatureParametric_PopulatePassLocs(int pass, Shader *shader)
{
    static uintptr_t locsKey[2] = {0};
    if (!shader || shader->id == 0 || !shader->locs || shader->id == rlGetShaderIdDefault() ||
        (s_natureParametricShaderId[pass] == shader->id && locsKey[pass] == (uintptr_t)shader->locs))
        return;

    const bool shadow = (pass == 1);
    s_natureParameterLoc[pass] = GetShaderLocation(*shader, "u_bladeParameters");
    s_natureParameterColumnsLoc[pass] = GetShaderLocation(*shader, "u_bladeParameterColumns");
    s_natureBladeOffsetLoc[pass] = GetShaderLocation(*shader, "u_bladeOffset");
    s_natureBladeCountLoc[pass] = GetShaderLocation(*shader, "u_bladesPerTuft");
    s_natureCanonicalLoc[pass] = GetShaderLocation(*shader, "u_canonicalBladeData");
    s_natureCanonicalBladesLoc[pass] = GetShaderLocation(*shader, "u_canonicalBlades");
    s_natureGeometryLodLoc[pass] = GetShaderLocation(*shader, "u_geometryLod");
    s_natureTuftOffsetLoc[pass] = GetShaderLocation(*shader, "u_chunkTuftOffset");
    s_natureWorldOffsetLoc[pass] = GetShaderLocation(*shader, "u_worldOffset");
    s_natureCompactLoc[pass] = GetShaderLocation(*shader, "u_compactTuftSubmission");
    s_natureWindFieldDetailLoc[pass] = GetShaderLocation(*shader, "u_windFieldDetail");
    s_natureWindWaveLoc[pass] = GetShaderLocation(*shader, "u_windWaveMap");
    s_natureWindWaveEnabledLoc[pass] = GetShaderLocation(*shader, "u_windWaveEnabled");
    static const char *samplers[4] = {"u_windCacheMap", "u_interactionMap", "shadowMap", "staticShadowMap"};
    for (int i = 0; i < 4; i++)
        s_natureReceiverSamplerLoc[pass][i] = GetShaderLocation(*shader, samplers[i]);
    shader->locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(*shader, "vertexPosition");
    shader->locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(*shader, "mvp");
    shader->locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*shader, "matModel");
    shader->locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(*shader, "colDiffuse");
    if (!shadow)
    {
        s_natureTuftLodBandsLoc = GetShaderLocation(*shader, "u_tuftLodBands");
        s_natureTuftLodLevelLoc = GetShaderLocation(*shader, "u_tuftLodLevel");
        s_natureTuftLodCameraLoc = GetShaderLocation(*shader, "u_tuftLodCamera");
        s_natureTuftFadeRangeLoc = GetShaderLocation(*shader, "u_tuftFadeRange");
        s_natureVisibleIdsLoc = GetShaderLocation(*shader, "u_visibleTuftIds");
        s_natureVisibleOffsetLoc = GetShaderLocation(*shader, "u_visibleTuftOffset");
        s_natureGpuIndirectLoc = GetShaderLocation(*shader, "u_gpuIndirect");
        if (s_natureTuftLodBandsLoc < 0 || s_natureTuftLodLevelLoc < 0 ||
            s_natureTuftLodCameraLoc < 0 || s_natureTuftFadeRangeLoc < 0)
            TraceLog(LOG_WARNING, "MEADOW_PARAMETRIC: missing LOD uniforms; using expanded mesh fallback");
        MapShadow_ConfigureShader(*shader);
        VFXLight_RegisterShader(*shader);
    }
    (void)Nature_GetCachedLocs(*shader);
    s_natureParametricShaderId[pass] = shader->id;
    locsKey[pass] = (uintptr_t)shader->locs;
}

static Shader NatureParametric_Shader(bool shadow)
{
    const int pass = shadow ? 1 : 0;
    Shader *shader = shadow ? &s_natureParametricShadowShader : &s_natureParametricShader;
    if (shader->id == 0)
    {
        const char *vertexPath = shadow ? "maps/toolkit/shaders/nature_shadow_parametric.vs"
            : rlvkDrawVertexArrayElementsIndirect != NULL ? "maps/toolkit/shaders/nature_lit_parametric.vs"
                                                         : "maps/toolkit/shaders/nature_lit_parametric_gl.vs";
        const char *fragmentPath = shadow ? "maps/toolkit/shaders/nature_shadow.fs"
                                          : "maps/toolkit/shaders/nature_opaque.fs";
        *shader = ResourceManager_LoadShader(vertexPath, fragmentPath);
    }
    if (!shader->id || !shader->locs || shader->id == rlGetShaderIdDefault())
    {
        *shader = (Shader){0};
        s_natureParametricShaderId[pass] = 0;
        return *shader;
    }
    NatureParametric_PopulatePassLocs(pass, shader);
    return *shader;
}

static Shader NatureParametric_VisibleShader(bool noState, bool noDebug)
{
    const int idx = (noState ? 1 : 0) | (noDebug ? 2 : 0);
    if (idx == 0)
        return NatureParametric_Shader(false);
    Shader *shader = &s_natureParametricVisibleVariants[idx];
    if (shader->id == 0)
    {
        const char *vertexPath = rlvkDrawVertexArrayElementsIndirect != NULL
            ? "maps/toolkit/shaders/nature_lit_parametric.vs"
            : "maps/toolkit/shaders/nature_lit_parametric_gl.vs";
        char defines[96];
        snprintf(defines, sizeof(defines), "%s%s",
                 noState ? "#define NATURE_NO_GRASS_STATE 1\n" : "",
                 noDebug ? "#define NATURE_NO_DEBUG 1\n" : "");
        *shader = ResourceManager_LoadShaderVariant(
            vertexPath, "maps/toolkit/shaders/nature_opaque.fs", defines);
    }
    if (!shader->id || !shader->locs || shader->id == rlGetShaderIdDefault())
        return NatureParametric_Shader(false);
    NatureParametric_PopulatePassLocs(0, shader);
    return *shader;
}

static bool NatureParametric_BuildTemplate(NatureTuftTemplate *mesh, int blades, int segments)
{
    if (!mesh || blades < 1 || blades > NATURE_TEMPLATE_MAX_VERTICES ||
        segments < 1 || segments > NATURE_TEMPLATE_MAX_VERTICES)
        return false;
    const int reqVerts = blades * (2 * segments + 1);
    const int reqIndices = blades * (6 * (segments - 1) + 3);
    if (reqVerts > NATURE_TEMPLATE_MAX_VERTICES || reqIndices > NATURE_TEMPLATE_MAX_INDICES)
        return false;

    Vector3 vertices[NATURE_TEMPLATE_MAX_VERTICES];
    unsigned short indices[NATURE_TEMPLATE_MAX_INDICES];
    int vertexCount = 0, indexCount = 0;
    const float tipStart = (segments == 2) ? 0.64f : (segments > 2 ? 0.78f : 0.0f);
    const int bodySegments = segments - 1;
    const float invBody = (bodySegments > 0) ? (1.0f / (float)bodySegments) : 0.0f;

    for (int blade = 0; blade < blades; blade++)
    {
        const unsigned short bladeBase = (unsigned short)vertexCount;
        for (int ring = 0; ring <= bodySegments; ring++)
        {
            const float frac = (float)ring * invBody;
            const float t = (ring == 0) ? 0.0f : (tipStart * powf(frac, 0.96f));
            const float zTag = (float)blade + (ring == 0 ? 0.25f : 0.50f);
            vertices[vertexCount++] = (Vector3){-1.0f, t, zTag};
            vertices[vertexCount++] = (Vector3){1.0f, t, zTag};
        }
        vertices[vertexCount++] = (Vector3){0.0f, 1.0f, (float)blade + 0.75f};

        for (int segment = 0; segment < bodySegments; segment++)
        {
            const unsigned short b0 = (unsigned short)(bladeBase + segment * 2);
            indices[indexCount++] = b0;
            indices[indexCount++] = (unsigned short)(b0 + 1);
            indices[indexCount++] = (unsigned short)(b0 + 3);
            indices[indexCount++] = b0;
            indices[indexCount++] = (unsigned short)(b0 + 3);
            indices[indexCount++] = (unsigned short)(b0 + 2);
        }
        const unsigned short tipBase = (unsigned short)(bladeBase + bodySegments * 2);
        indices[indexCount++] = tipBase;
        indices[indexCount++] = (unsigned short)(tipBase + 1);
        indices[indexCount++] = (unsigned short)(tipBase + 2);
    }

    mesh->vao = rlLoadVertexArray();
    if (!mesh->vao || !rlEnableVertexArray(mesh->vao))
        return false;
    mesh->vertices = rlLoadVertexBuffer(vertices, vertexCount * (int)sizeof(Vector3), false);
    if (!mesh->vertices)
    {
        rlDisableVertexArray();
        return false; // NatureParametric_Destroy owns the partially built template.
    }
    rlSetVertexAttribute(0, 3, RL_FLOAT, false, (int)sizeof(Vector3), 0);
    rlEnableVertexAttribute(0);
    mesh->indices = rlLoadVertexBufferElement(indices, indexCount * (int)sizeof(unsigned short), false);
    rlDisableVertexArray();
    mesh->indexCount = indexCount;
    mesh->vertexCount = vertexCount;
    mesh->blades = blades;
    mesh->segments = segments;
    return mesh->vao != 0 && mesh->vertices != 0 && mesh->indices != 0;
}

static void NatureParametric_Destroy(MapMeadowSurface *meadow)
{
    NatureParametricMeadow *data = meadow->parametric;
    if (!data)
        return;
    if (s_activeParametricMeadow == data)
    {
        if (s_activeParametricVao != 0)
        {
            rlDisableVertexArray();
            s_activeParametricVao = 0;
        }
        s_activeParametricMeadow = NULL;
        s_activeParametricPass = -1;
        s_activeParametricLod = -1;
        s_activeParametricCompact = -1;
        s_activeParametricIdsBound = false;
    }
    if (data->parameters.id)
        UnloadTexture(data->parameters);
    if (data->visibleIds.id)
        UnloadTexture(data->visibleIds);
    if (data->tuftBoundsSsbo)
        rlUnloadShaderBuffer(data->tuftBoundsSsbo);
    if (data->visibleIdsSsbo)
        rlUnloadShaderBuffer(data->visibleIdsSsbo);
    if (data->indirectSsbo)
        rlUnloadShaderBuffer(data->indirectSsbo);
    for (int lod = 0; lod < NATURE_PARAMETRIC_LODS + 1; lod++)
    {
        if (data->templates[lod].vao)
            rlUnloadVertexArray(data->templates[lod].vao);
        if (data->templates[lod].vertices)
            rlUnloadVertexBuffer(data->templates[lod].vertices);
        if (data->templates[lod].indices)
            rlUnloadVertexBuffer(data->templates[lod].indices);
    }
    MemFree(data->ranges);
    MemFree(data->roots);
    MemFree(data->ranks);
    MemFree(data->idFloats);
    MemFree(data->idPixels);
    MemFree(data->macroScaleSq);
    MemFree(data->visibleLods);
    MemFree(data->drawOrder);
    MemFree(data->drawDepth);
    MemFree(data->chunkDistCache);
    MemFree(data);
    meadow->parametric = NULL;
}

static void NatureParametric_EnsureMacroScaleCache(NatureParametricMeadow *data, Vector3 worldOffset)
{
    if (data->macroScaleValid &&
        data->cachedMacroOffset.x == worldOffset.x &&
        data->cachedMacroOffset.z == worldOffset.z)
        return;

    const Vector3 *restrict roots = data->roots;
    float *restrict scaleSq = data->macroScaleSq;
    const int n = data->tuftCount;
    const float offX = worldOffset.x;
    const float offZ = worldOffset.z;
    for (int id = 0; id < n; id++)
    {
        const float wx = roots[id].x + offX;
        const float wz = roots[id].z + offZ;
        float s1, c1, s2, c2;
        Nature_FastSinCos(wx * 0.085f + wz * 0.062f, &s1, &c1);
        Nature_FastSinCos(wz * 0.125f - wx * 0.071f + 1.4f, &s2, &c2);
        const float macroNoise = s1 * 0.55f + c2 * 0.45f;
        const float scale = fmaxf(0.0f, 1.0f + macroNoise * 0.14f);
        scaleSq[id] = scale * scale;
    }
    data->cachedMacroOffset = worldOffset;
    data->macroScaleValid = true;
}

static void NatureParametric_BuildGpuBounds(Vector4 *bounds, const MapMeadowPlacement *placements,
                                            const int *sortedIndices, int count)
{
    // The first count records preserve atlas IDs. Two appended records per group
    // enclose all roots and carry the largest legacy culling sphere radius.
    Vector4 *blocks = bounds + count;
    for (int first = 0; first < count; first += NATURE_GPU_CULL_GROUP_SIZE)
    {
        const int group = first / NATURE_GPU_CULL_GROUP_SIZE;
        const int groupEnd = first + NATURE_GPU_CULL_GROUP_SIZE;
        const int end = groupEnd < count ? groupEnd : count;
        Vector3 minimum = placements[sortedIndices[first]].position;
        Vector3 maximum = minimum;
        float reachMax = 0.0f;
        bool valid = true;
        for (int i = first; i < end; i++)
        {
            const MapMeadowPlacement *pl = &placements[sortedIndices[i]];
            const Vector3 p = pl->position;
            const float reach = fmaxf(0.85f, pl->radius + pl->height * 1.15f);
            bounds[i] = (Vector4){p.x, p.y, p.z, reach};
            minimum = Vector3Min(minimum, p);
            maximum = Vector3Max(maximum, p);
            reachMax = fmaxf(reachMax, reach);
            valid = valid && isfinite(p.x) && isfinite(p.y) && isfinite(p.z) && isfinite(reach);
        }
        blocks[group * 2] = (Vector4){minimum.x, minimum.y, minimum.z, valid ? reachMax : -1.0f};
        blocks[group * 2 + 1] = (Vector4){maximum.x, maximum.y, maximum.z, 0.0f};
    }
}

// Preserve the exact local-space root bounds used by meadow_cull.comp. The
// ordinary CPU chunk visibility uses different margins and cannot reject
// GPU patches. A single unbounded group must keep the full submission.
static void NatureParametric_MergeGpuBlocks(const Vector4 *blocks, int groupCount,
                                             Vector4 *minimum, Vector4 *maximum)
{
    *minimum = (Vector4){0, 0, 0, -1};
    *maximum = (Vector4){0};
    for (int i = 0; i < groupCount; i++)
    {
        const Vector4 lo = blocks[i * 2], hi = blocks[i * 2 + 1];
        if (!(lo.w >= 0.0f))
        {
            minimum->w = -1.0f;
            return;
        }
        if (i == 0)
        {
            *minimum = lo;
            *maximum = hi;
            continue;
        }
        minimum->x = fminf(minimum->x, lo.x);
        minimum->y = fminf(minimum->y, lo.y);
        minimum->z = fminf(minimum->z, lo.z);
        minimum->w = fmaxf(minimum->w, lo.w);
        maximum->x = fmaxf(maximum->x, hi.x);
        maximum->y = fmaxf(maximum->y, hi.y);
        maximum->z = fmaxf(maximum->z, hi.z);
    }
}

// A bit means that the shader *may* write instances. Leave stochastic LOD
// transitions and exact sphere tests to compute, including the jittered
// full-curve cutoff, which uses unweighted 3D distance.
static unsigned int NatureParametric_GpuBandMask(Vector4 lo, Vector4 hi, Vector3 eye,
                                                 const Vector4 planes[6], Vector4 bands,
                                                 float drawDistance, float curveDistance)
{
    if (!(lo.w >= 0.0f))
        return curveDistance > 0.0f ? 15u : 7u;
    for (int i = 0; i < 6; i++)
    {
        const Vector4 p = planes[i];
        const float x = p.x * (p.x >= 0.0f ? hi.x : lo.x);
        const float y = p.y * (p.y >= 0.0f ? hi.y : lo.y);
        const float z = p.z * (p.z >= 0.0f ? hi.z : lo.z);
        const float tolerance = (1.0f + fabsf(x) + fabsf(y) + fabsf(z) + fabsf(p.w) + lo.w) / 65536.0f;
        if (x + y + z + p.w + lo.w < -tolerance)
            return 0u;
    }

    const float nx = fmaxf(0.0f, fmaxf(lo.x - eye.x, eye.x - hi.x));
    const float ny = fmaxf(0.0f, fmaxf(lo.y - eye.y, eye.y - hi.y));
    const float nz = fmaxf(0.0f, fmaxf(lo.z - eye.z, eye.z - hi.z));
    const float fx = fmaxf(fabsf(lo.x - eye.x), fabsf(hi.x - eye.x));
    const float fy = fmaxf(fabsf(lo.y - eye.y), fabsf(hi.y - eye.y));
    const float fz = fmaxf(fabsf(lo.z - eye.z), fabsf(hi.z - eye.z));
    const float nearXZ = nx * nx + nz * nz;
    const float farXZ = fx * fx + fz * fz;
    // Outward-rounded bounds cover the +/-14% warp in ClassifyTuft.
    const float nearest = sqrtf(nearXZ + ny * ny * 0.1225f) * 0.859f - 0.01f;
    const float farthest = sqrtf(farXZ + fy * fy * 0.1225f) * 1.141f + 0.01f;
    if (drawDistance > 0.0f && nearest > drawDistance)
        return 0u;

    unsigned int mask = 0;
    for (int lod = 0; lod < 3; lod++)
        if (NatureParametric_LodIntersectsSphere(lod, nearest, farthest, bands))
            mask |= 1u << lod;
    if ((mask & 1u) && curveDistance > 0.0f)
    {
        if (sqrtf(farXZ + fy * fy) * 1.001f + 0.01f >= curveDistance)
            mask |= 1u << NATURE_CURVE_BAND;
        if (sqrtf(nearXZ + ny * ny) * 0.999f - 0.01f > 1.4f * curveDistance)
            mask &= ~1u;
    }
    return mask;
}

static float NatureParametric_GrowBladeCasterBounds(BoundingBox *bounds, const NatureBladeDescriptor *d,
                                                    float shadowWidthScale, float quantum)
{
    // Bézier positions lie inside their control hull. The shadow shader's
    // widest shape profile is the alpine sheath (1.22), plus the spine arch.
    const Vector3 minimum = Vector3Min(Vector3Min(d->p0, d->p1), Vector3Min(d->p2, d->p3));
    const Vector3 maximum = Vector3Max(Vector3Max(d->p0, d->p1), Vector3Max(d->p2, d->p3));
    bounds->min = Vector3Min(bounds->min, minimum);
    bounds->max = Vector3Max(bounds->max, maximum);
    const float width = fabsf(d->width) * shadowWidthScale;
    return fmaxf(width * (0.54f * 1.22f * 1.40f), 0.020f) + width * 0.145f + 0.5f * quantum;
}

static Texture2D NatureParametric_CreateAtlas(
    NatureParametricMeadow *data, const MapMeadowSurface *meadow,
    const MapMeadowPlacement *placements, const int *sortedIndices,
    MapMeadowStyle style, const int blades[4], const int segments[4],
    const float widths[4], int atlasLods, size_t total, int height, int columns)
{
    const int width = columns * NATURE_PARAMETER_ROW_BLADES;
    const size_t bytes = (size_t)width * (size_t)height * sizeof(Vector4);
    if (bytes > UINT_MAX) return (Texture2D){0};
    Vector4 *pixels = (Vector4 *)MemAlloc((unsigned int)bytes);
    if (!pixels) return (Texture2D){0};
    const size_t liveTexels = total * (size_t)columns;
    memset(pixels + liveTexels, 0, bytes - liveTexels * sizeof(Vector4));

    const int biomeForm = (style.growthForm == MAP_MEADOW_GROWTH_XERIC_TUSSOCK)    ? 1
                          : (style.growthForm == MAP_MEADOW_GROWTH_ALPINE_MAT)     ? 2
                          : (style.growthForm == MAP_MEADOW_GROWTH_METALLIC_SEDGE) ? 3
                                                                                   : 0;
    const float biomeMetaBase = (float)(biomeForm * 16384);
    const float kTwoPi = 6.2831853f;
    const float kInvTwoPi = 1.0f / 6.2831853f;
    const bool legacyCasters = Nature_UseLegacyCasterPath();
    const float shadowWidthScale = data->canonical
        ? powf((float)blades[0] / (float)blades[3], 0.35f) * 1.06f : 1.0f;

    int cursor = 0;
    for (int lod = 0; lod < atlasLods; lod++)
    {
        for (int chunk = 0; chunk < meadow->chunkCount; chunk++)
        {
            data->ranges[chunk].offset[lod] = cursor;
            MapMeadowChunk *drawChunk = &meadow->chunks[chunk];
            const bool buildCasterBounds = !legacyCasters && drawChunk->realShadowReady &&
                                           (data->canonical || lod == 3);
            BoundingBox casterBounds = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
            float casterPad = 0.0f;
            const int start = data->ranges[chunk].tuftOffset;
            const int end = start + data->ranges[chunk].count;
            for (int t = start; t < end; t++)
            {
                const int i = sortedIndices[t];
                NatureClumpContext clumpCtx;
                Nature_PrepareClumpContext(&placements[i], style, &clumpCtx);
                for (int blade = 0; blade < blades[lod]; blade++)
                {
                    const NatureBladeDescriptor d = Nature_DescribeMeadowBladeCtx(
                        &placements[i], &clumpCtx, i, blade, style, blades[lod], segments[lod], widths[lod], true);
                    Vector4 *v = pixels + (size_t)cursor++ * columns;
                    const float packedRoot = (float)d.rootColor.r + (float)d.rootColor.g * 256.0f +
                                             (float)d.rootColor.b * 65536.0f;
                    const float packedTip = (float)d.tipColor.r + (float)d.tipColor.g * 256.0f +
                                            (float)d.tipColor.b * 65536.0f;
                    float wrappedAngle = d.leanAngle - floorf(d.leanAngle * kInvTwoPi) * kTwoPi;
                    if (wrappedAngle < 0.0f)
                        wrappedAngle += kTwoPi;
                    float qAngle = floorf((wrappedAngle * kInvTwoPi) * 4096.0f);
                    if (qAngle > 4095.0f)
                        qAngle = 4095.0f;
                    const float packedMeta = qAngle + (d.isReed ? 4096.0f : 0.0f) +
                                             (d.isSeedhead ? 8192.0f : 0.0f) + biomeMetaBase +
                                             (float)(d.grassTier & 3u) * 65536.0f;
                    const Vector4 values[5] = {
                        {d.p0.x, d.p0.y, d.p0.z, d.phase},
                        {d.p1.x, d.p1.y, d.p1.z, d.width},
                        {d.p2.x, d.p2.y, d.p2.z, packedRoot},
                        {d.p3.x, d.p3.y, d.p3.z, packedTip},
                        {d.clump.x, d.clump.y, d.clump.z, packedMeta}};
                    if (columns == NATURE_PACKED_PARAMETER_COLUMNS)
                    {
                        if (!NatureAtlas_PackBlade(values, v))
                        {
                            MemFree(pixels);
                            return (Texture2D){0};
                        }
                    }
                    else memcpy(v, values, sizeof(values));
                    if (buildCasterBounds)
                    {
                        const float quantum = (columns == NATURE_PACKED_PARAMETER_COLUMNS) ? v[2].z : 0.0f;
                        casterPad = fmaxf(casterPad, NatureParametric_GrowBladeCasterBounds(
                            &casterBounds, &d, shadowWidthScale, quantum));
                    }
                }
            }
            if (buildCasterBounds && end > start)
            {
                const Vector3 pad = {casterPad, casterPad, casterPad};
                drawChunk->shadowBounds = (BoundingBox){Vector3Subtract(casterBounds.min, pad),
                                                       Vector3Add(casterBounds.max, pad)};
                drawChunk->shadowBoundsReady = true;
            }
        }
    }
    const Image image = {
        .data = pixels, .width = width, .height = height, .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32
    };
    const Texture2D texture = LoadTextureFromImage(image);
    MemFree(pixels);
    return texture;
}

static bool NatureParametric_Create(MapMeadowSurface *meadow,
                                    const MapMeadowPlacement *placements, int count, MapMeadowStyle style)
{
    if (!meadow || !placements || count <= 0 || !(style.chunkSize > 0.0f) ||
        !isfinite(style.chunkSize) || style.bladesPerClump < 1 || style.bladesPerClump > 10 ||
        style.bladeSegments < 1 || style.bladeSegments > 6 ||
        (uint64_t)count * (unsigned int)style.bladesPerClump >
            (uint64_t)NATURE_PARAMETER_ROW_BLADES * NATURE_PARAMETER_MAX_ROWS)
        return false;
    const char *renderer = getenv("WUXING_MEADOW_RENDERER");
    if (style.texturePath || style.hasPlumes ||
        (renderer && strcmp(renderer, "legacy") == 0))
        return false;
    Shader visible = NatureParametric_Shader(false);
    if (visible.id == 0 || visible.id == rlGetShaderIdDefault() || !visible.locs || visible.locs[SHADER_LOC_MATRIX_MVP] < 0 ||
        s_natureParameterLoc[0] < 0 ||
        s_natureTuftLodBandsLoc < 0 || s_natureTuftLodLevelLoc < 0 ||
        s_natureTuftLodCameraLoc < 0 || s_natureTuftFadeRangeLoc < 0)
        return false;
    const bool shadows = (style.shadowDistance > 0.0f);
    if (shadows)
    {
        Shader shadowSh = NatureParametric_Shader(true);
        if (shadowSh.id == 0 || shadowSh.id == rlGetShaderIdDefault() || !shadowSh.locs ||
            shadowSh.locs[SHADER_LOC_MATRIX_MVP] < 0 || s_natureParameterLoc[1] < 0)
            return false;
    }
    for (int pass = 0; pass < (shadows ? 2 : 1); pass++)
    {
        if (s_natureCanonicalLoc[pass] < 0 || s_natureCanonicalBladesLoc[pass] < 0 ||
            s_natureGeometryLodLoc[pass] < 0 || s_natureTuftOffsetLoc[pass] < 0 ||
            s_natureWorldOffsetLoc[pass] < 0 || s_natureBladeCountLoc[pass] < 0 ||
            s_natureBladeOffsetLoc[pass] < 0)
            return false;
    }
    if (s_natureCompactLoc[0] < 0 || s_natureVisibleIdsLoc < 0 || s_natureVisibleOffsetLoc < 0)
        return false;

    int *cellCounts = NULL, *cellToChunk = NULL, *chunkWriteCursor = NULL, *sortedIndices = NULL;

    float minX = placements[0].position.x, maxX = minX;
    float minZ = placements[0].position.z, maxZ = minZ;
    for (int i = 1; i < count; i++)
    {
        const float px = placements[i].position.x;
        const float pz = placements[i].position.z;
        if (px < minX)
            minX = px;
        if (px > maxX)
            maxX = px;
        if (pz < minZ)
            minZ = pz;
        if (pz > maxZ)
            maxZ = pz;
    }
    const float invChunkSize = 1.0f / style.chunkSize;
    const float colsF = fmaxf(1.0f, ceilf((maxX - minX + 0.001f) * invChunkSize));
    const float rowsF = fmaxf(1.0f, ceilf((maxZ - minZ + 0.001f) * invChunkSize));
    const double cells = (double)colsF * rowsF;
    if (!isfinite(invChunkSize) || !isfinite(cells) || cells > INT_MAX ||
        cells * sizeof(int) > UINT_MAX)
        return false;
    const int columns = (int)colsF, rows = (int)rowsF;
    const int capacity = columns * rows;

    NatureParametricMeadow *data = (NatureParametricMeadow *)MemAlloc((unsigned int)sizeof(*data));
    if (!data)
        return false;
    memset(data, 0, sizeof(*data));
    meadow->parametric = data;

    cellCounts = (int *)MemAlloc((unsigned int)capacity * sizeof(int));
    cellToChunk = (int *)MemAlloc((unsigned int)capacity * sizeof(int));
    sortedIndices = (int *)MemAlloc((unsigned int)count * sizeof(int));
    if (!cellCounts || !cellToChunk || !sortedIndices)
        goto failed;
    memset(cellCounts, 0, (size_t)capacity * sizeof(int));

    for (int i = 0; i < count; i++)
    {
        int col = (int)((placements[i].position.x - minX) * invChunkSize);
        int row = (int)((placements[i].position.z - minZ) * invChunkSize);
        col = col < 0 ? 0 : (col >= columns ? columns - 1 : col);
        row = row < 0 ? 0 : (row >= rows ? rows - 1 : row);
        cellCounts[row * columns + col]++;
    }

    int activeChunks = 0;
    for (int cell = 0; cell < capacity; cell++)
        cellToChunk[cell] = cellCounts[cell] > 0 ? activeChunks++ : -1;
    if (activeChunks == 0)
        goto failed;

    if ((uint64_t)activeChunks * sizeof(*meadow->chunks) > UINT_MAX ||
        (uint64_t)activeChunks * sizeof(*data->ranges) > UINT_MAX)
        goto failed;

    data->ranges = (NatureTuftRange *)MemAlloc((unsigned int)activeChunks * sizeof(*data->ranges));
    meadow->chunks = (MapMeadowChunk *)MemAlloc((unsigned int)activeChunks * sizeof(*meadow->chunks));
    chunkWriteCursor = (int *)MemAlloc((unsigned int)activeChunks * sizeof(int));
    if (!data->ranges || !meadow->chunks || !chunkWriteCursor)
        goto failed;
    memset(data->ranges, 0, (size_t)activeChunks * sizeof(*data->ranges));
    memset(meadow->chunks, 0, (size_t)activeChunks * sizeof(*meadow->chunks));

    meadow->chunkCount = activeChunks;
    data->rangeCapacity = activeChunks;

    int runningTuftOffset = 0;
    for (int row = 0; row < rows; row++)
    {
        for (int col = 0; col < columns; col++)
        {
            const int cell = row * columns + col;
            const int chunk = cellToChunk[cell];
            if (chunk < 0)
                continue;
            const float x0 = minX + (float)col * style.chunkSize;
            const float z0 = minZ + (float)row * style.chunkSize;
            data->ranges[chunk].count = cellCounts[cell];
            data->ranges[chunk].tuftOffset = runningTuftOffset;
            data->ranges[chunk].minimum = (Vector2){x0, z0};
            chunkWriteCursor[chunk] = runningTuftOffset;
            runningTuftOffset += cellCounts[cell];
        }
    }

    for (int i = 0; i < count; i++)
    {
        int col = (int)((placements[i].position.x - minX) * invChunkSize);
        int row = (int)((placements[i].position.z - minZ) * invChunkSize);
        col = col < 0 ? 0 : (col >= columns ? columns - 1 : col);
        row = row < 0 ? 0 : (row >= rows ? rows - 1 : row);
        const int chunk = cellToChunk[row * columns + col];
        sortedIndices[chunkWriteCursor[chunk]++] = i;
    }

    data->shadow = shadows;
    data->tuftCount = count;
    data->canonicalBlades = style.bladesPerClump;
    data->canonical = style.bladesPerClump >= 3 && style.bladeSegments >= 2 &&
                      style.growthForm != MAP_MEADOW_GROWTH_REED &&
                      style.growthForm != MAP_MEADOW_GROWTH_PAMPAS;
    if (data->canonical && style.growthForm == MAP_MEADOW_GROWTH_AUTO && !style.useGrassTiers)
    {
        for (int i = 0; i < count; i++)
        {
            if (placements[i].tier == MAP_GRASS_TIER_AUTO && placements[i].height > 0.95f)
            {
                data->canonical = false;
                break;
            }
        }
    }

    const char *submission = getenv("WUXING_MEADOW_SUBMISSION");
    data->compact = !submission || strcmp(submission, "legacy") != 0;
    const char *order = getenv("WUXING_MEADOW_ORDER");
    data->nearFirst = !order || (strcmp(order, "none") != 0 && strcmp(order, "unsorted") != 0);
    const char *trace = getenv("WUXING_MEADOW_SUBMISSION_TRACE");
    data->traceEnabled = trace && *trace && *trace != '0';

    for (int chunk = 0; chunk < meadow->chunkCount; chunk++)
    {
        const int start = data->ranges[chunk].tuftOffset;
        const int end = start + data->ranges[chunk].count;
        const Vector3 pFirst = placements[sortedIndices[start]].position;
        float cMinX = pFirst.x, cMaxX = pFirst.x;
        float cMinY = pFirst.y, cMaxY = pFirst.y;
        float cMinZ = pFirst.z, cMaxZ = pFirst.z;
        float maxTuftReach = 0.85f;

        for (int t = start; t < end; t++)
        {
            const MapMeadowPlacement *pl = &placements[sortedIndices[t]];
            const Vector3 p = pl->position;
            if (p.x < cMinX)
                cMinX = p.x;
            if (p.x > cMaxX)
                cMaxX = p.x;
            if (p.y < cMinY)
                cMinY = p.y;
            if (p.y > cMaxY)
                cMaxY = p.y;
            if (p.z < cMinZ)
                cMinZ = p.z;
            if (p.z > cMaxZ)
                cMaxZ = p.z;
            const float reach = pl->radius + pl->height * 1.15f;
            if (reach > maxTuftReach)
                maxTuftReach = reach;
        }

        const Vector3 center = {
            (cMinX + cMaxX) * 0.5f,
            (cMinY + cMaxY) * 0.5f + 0.25f,
            (cMinZ + cMaxZ) * 0.5f};
        float maxDistSq = 0.0f;
        for (int t = start; t < end; t++)
        {
            const Vector3 d = Vector3Subtract(placements[sortedIndices[t]].position, center);
            const float d2 = d.x * d.x + d.y * d.y + d.z * d.z;
            if (d2 > maxDistSq)
                maxDistSq = d2;
        }

        meadow->chunks[chunk] = (MapMeadowChunk){
            .center = center,
            .radius = sqrtf(maxDistSq) + maxTuftReach,
            .midReady = true,
            .realShadowReady = shadows,
            .ready = true};
    }

    const int blades[4] = {
        style.bladesPerClump,
        style.bladesPerClump >= 4 ? 3 : style.bladesPerClump,
        style.bladesPerClump >= 3 ? 2 : style.bladesPerClump,
        style.bladesPerClump >= 4 ? 3 : style.bladesPerClump};
    const int segments[4] = {
        (style.bladeSegments >= 4) ? 4 : style.bladeSegments,
        style.bladeSegments >= 2 ? 2 : 1,
        1,
        style.bladeSegments >= 2 ? 2 : 1};

    const float baseBlades = (float)(blades[0] > 0 ? blades[0] : 1);
    const float widths[4] = {
        1.0f,
        powf(baseBlades / (float)blades[1], 0.48f),
        powf(baseBlades / (float)blades[2], 0.56f) * 1.18f,
        powf(baseBlades / (float)blades[3], 0.54f) * 1.25f};

    const int geometryLods = shadows ? 4 : 3;
    const int atlasLods = data->canonical ? 1 : geometryLods;
    uint64_t total = 0;
    for (int lod = 0; lod < atlasLods; lod++)
        total += (uint64_t)count * (unsigned int)blades[lod];
    if (total == 0 || total > (uint64_t)NATURE_PARAMETER_ROW_BLADES * NATURE_PARAMETER_MAX_ROWS)
        goto failed;
    const int height = (int)((total + NATURE_PARAMETER_ROW_BLADES - 1) / NATURE_PARAMETER_ROW_BLADES);
    const char *atlasMode = getenv("WUXING_MEADOW_ATLAS");
    const bool envPacked = atlasMode && strcmp(atlasMode, "packed") == 0;
    const bool envOff = atlasMode && strcmp(atlasMode, "0") == 0;
    const bool requestPacking = data->canonical && !envOff && (style.packedAtlas || envPacked);
    const bool enablePacking = requestPacking &&
                               s_natureParameterColumnsLoc[0] >= 0 &&
                               (!shadows || s_natureParameterColumnsLoc[1] >= 0);
    if (requestPacking && !enablePacking)
        TraceLog(LOG_WARNING, "MEADOW_PARAMETRIC: packed atlas layout uniforms unavailable");
    data->parameterColumns = enablePacking ? NATURE_PACKED_PARAMETER_COLUMNS : NATURE_PARAMETER_COLUMNS;
    data->parameters = NatureParametric_CreateAtlas(data, meadow, placements, sortedIndices, style,
        blades, segments, widths, atlasLods, (size_t)total, height, data->parameterColumns);
    if (!data->parameters.id && enablePacking)
    {
        TraceLog(LOG_WARNING, "MEADOW_PARAMETRIC: packed atlas creation failed, using full precision");
        data->parameterColumns = NATURE_PARAMETER_COLUMNS;
        data->parameters = NatureParametric_CreateAtlas(data, meadow, placements, sortedIndices, style,
            blades, segments, widths, atlasLods, (size_t)total, height, data->parameterColumns);
    }
    if (!data->parameters.id) goto failed;
    if (data->canonical)
    {
        for (int chunk = 0; chunk < meadow->chunkCount; chunk++)
            for (int lod = 1; lod < geometryLods; lod++)
                data->ranges[chunk].offset[lod] = data->ranges[chunk].offset[0];
    }
    SetTextureFilter(data->parameters, TEXTURE_FILTER_POINT);
    SetTextureWrap(data->parameters, TEXTURE_WRAP_CLAMP);

    for (int lod = 0; lod < geometryLods; lod++)
        if (!NatureParametric_BuildTemplate(&data->templates[lod], blades[lod], segments[lod]))
            goto failed;

    bool splitCurves = false;
    if (data->canonical && data->compact && s_natureGpuIndirectLoc >= 0 &&
        rlvkDrawVertexArrayElementsIndirect != NULL && rlvkShaderBuffersPrepareWrite != NULL)
    {
        const char *gpuCullEnv = getenv("WUXING_MEADOW_GPU_CULL");
        if (!gpuCullEnv || strcmp(gpuCullEnv, "0") != 0)
        {
            const char *useBlocks = getenv("WUXING_MEADOW_GPU_BLOCKS");
            data->gpuBlockCulling = (!useBlocks || strcmp(useBlocks, "0") != 0) ? 1 : 0;
            if (!s_meadowCullTried)
            {
                s_meadowCullTried = true;
                char *code = LoadFileText("maps/toolkit/shaders/meadow_cull.comp");
                if (code)
                {
                    unsigned int csId = rlLoadShader(code, RL_COMPUTE_SHADER);
                    if (csId != 0)
                        s_meadowCullProg = rlLoadShaderProgramCompute(csId);
                    UnloadFileText(code);
                    if (s_meadowCullProg > 0)
                    {
                        s_cullTuftCountLoc = rlGetLocationUniform(s_meadowCullProg, "u_tuftCount");
                        s_cullBandStrideLoc = rlGetLocationUniform(s_meadowCullProg, "u_bandStride");
                        s_cullLodCamLoc = rlGetLocationUniform(s_meadowCullProg, "u_lodCam");
                        s_cullWorldOffsetLoc = rlGetLocationUniform(s_meadowCullProg, "u_worldOffset");
                        s_cullLodBandsLoc = rlGetLocationUniform(s_meadowCullProg, "u_lodBands");
                        s_cullDrawDistSqLoc = rlGetLocationUniform(s_meadowCullProg, "u_drawDistSq");
                        s_cullFadeStartSqLoc = rlGetLocationUniform(s_meadowCullProg, "u_fadeStartSq");
                        s_cullFrustumLoc = rlGetLocationUniform(s_meadowCullProg, "u_frustumPlanes");
                        s_cullBlockCullingLoc = rlGetLocationUniform(s_meadowCullProg, "u_useBlockCulling");
                        s_cullCurveRangeLoc = rlGetLocationUniform(s_meadowCullProg, "u_fullCurveDistance");
                    }
                }
            }
            if (s_meadowCullProg > 0 && s_cullTuftCountLoc >= 0 && s_cullBandStrideLoc >= 0 &&
                s_cullLodCamLoc >= 0 && s_cullWorldOffsetLoc >= 0 && s_cullLodBandsLoc >= 0 && s_cullDrawDistSqLoc >= 0 &&
                s_cullFadeStartSqLoc >= 0 && s_cullFrustumLoc >= 0 && s_cullBlockCullingLoc >= 0)
            {
                const int groupCount = (count + NATURE_GPU_CULL_GROUP_SIZE - 1) / NATURE_GPU_CULL_GROUP_SIZE;
                const unsigned int boundsBytes = (unsigned int)((size_t)(count + 2 * groupCount) * sizeof(Vector4));
                Vector4 *bounds = (Vector4 *)MemAlloc(boundsBytes);
                if (bounds)
                {
                    NatureParametric_BuildGpuBounds(bounds, placements, sortedIndices, count);
                    NatureParametric_MergeGpuBlocks(bounds + count, groupCount, &data->gpuRootMinReach, &data->gpuRootMax);
                    data->tuftBoundsSsbo = rlLoadShaderBuffer(boundsBytes, bounds, RL_STATIC_DRAW);
                    MemFree(bounds);
                    splitCurves = s_cullCurveRangeLoc >= 0 && segments[0] > 3 &&
                        style.growthForm == MAP_MEADOW_GROWTH_GRASS && style.fullCurveDistance > 0.0f &&
                        isfinite(style.fullCurveDistance);
                    const unsigned int bands = splitCurves ? 4u : 3u;
                    const size_t words = (size_t)count * (NATURE_GPU_TUFT_WORDS + bands);
                    data->visibleIdsSsbo = rlLoadShaderBuffer((unsigned int)(words * sizeof(unsigned int)), NULL, RL_DYNAMIC_COPY);
                    data->indirectSsbo = rlLoadShaderBuffer(5u * bands * sizeof(unsigned int), NULL, RL_DYNAMIC_COPY);
                    data->gpuCullReady = (data->tuftBoundsSsbo != 0 && data->visibleIdsSsbo != 0 && data->indirectSsbo != 0);
                }
            }
        }
    }

    // GPU indirect reads IDs from its SSBO; legacy submission needs no ID list.
    // Allocate CPU compaction storage only after the GPU capability check.
    if (data->gpuCullReady) {
        if (splitCurves && NatureParametric_BuildTemplate(&data->templates[NATURE_CURVE_TEMPLATE], blades[0], 2))
        {
            data->fullCurveDistance = style.fullCurveDistance;
            TraceLog(LOG_INFO, "MEADOW_CURVES: tufts=%d vertices=%d/%d blades=%d range=%.2f",
                     count, data->templates[0].vertexCount, data->templates[NATURE_CURVE_TEMPLATE].vertexCount,
                     blades[0], data->fullCurveDistance);
        }
        // Valid RGBA32F sampler descriptor for the inactive CPU ID-fetch branch.
        float dummyIds[4] = {0};
        Image dummy = {.data = dummyIds, .width = 1, .height = 1, .mipmaps = 1,
                       .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32};
        data->visibleIds = LoadTextureFromImage(dummy);
        if (!data->visibleIds.id) goto failed;
        SetTextureFilter(data->visibleIds, TEXTURE_FILTER_POINT);
        SetTextureWrap(data->visibleIds, TEXTURE_WRAP_CLAMP);
    } else {
        if (data->tuftBoundsSsbo) rlUnloadShaderBuffer(data->tuftBoundsSsbo);
        if (data->visibleIdsSsbo) rlUnloadShaderBuffer(data->visibleIdsSsbo);
        if (data->indirectSsbo) rlUnloadShaderBuffer(data->indirectSsbo);
        data->tuftBoundsSsbo = data->visibleIdsSsbo = data->indirectSsbo = 0;
        // Indirect draws need neither the CPU sort lists nor distances.
        data->drawOrder = (int *)MemAlloc((unsigned int)activeChunks * sizeof(*data->drawOrder));
        data->drawDepth = (float *)MemAlloc((unsigned int)activeChunks * sizeof(*data->drawDepth));
        if (!data->drawOrder || !data->drawDepth) goto failed;
        if (data->traceEnabled)
        {
            data->chunkDistCache = (float *)MemAlloc((unsigned int)activeChunks * sizeof(*data->chunkDistCache));
            if (!data->chunkDistCache) data->traceEnabled = false;
        }
        if (data->compact) {
            data->roots = (Vector3 *)MemAlloc((unsigned int)count * sizeof(*data->roots));
            data->ranks = (float *)MemAlloc((unsigned int)count * sizeof(*data->ranks));
            data->idFloats = (float *)MemAlloc((unsigned int)count * sizeof(*data->idFloats));
            data->macroScaleSq = (float *)MemAlloc((unsigned int)count * sizeof(*data->macroScaleSq));
            data->visibleLods = (unsigned char *)MemAlloc((unsigned int)count * sizeof(*data->visibleLods));
            const int idRows = (count + NATURE_VISIBLE_ID_ROW_TEXELS * 4 - 1) / (NATURE_VISIBLE_ID_ROW_TEXELS * 4);
            data->idPixelCount = idRows * NATURE_VISIBLE_ID_ROW_TEXELS * 4;
            data->idPixels = (float *)MemAlloc((unsigned int)data->idPixelCount * sizeof(float));
            if (!data->roots || !data->ranks || !data->idFloats || !data->macroScaleSq ||
                !data->visibleLods || !data->idPixels)
                goto failed;
            memset(data->idPixels, 0, (size_t)data->idPixelCount * sizeof(float));
            for (int id = 0; id < count; id++) {
                data->idFloats[id] = (float)id;
                data->roots[id] = placements[sortedIndices[id]].position;
                data->ranks[id] = NatureParametric_Rank(data->roots[id]);
            }

            Image idImage = {
                .data = data->idPixels,
                .width = NATURE_VISIBLE_ID_ROW_TEXELS,
                .height = idRows,
                .mipmaps = 1,
                .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32};
            data->visibleIds = LoadTextureFromImage(idImage);
            if (!data->visibleIds.id)
                goto failed;
            SetTextureFilter(data->visibleIds, TEXTURE_FILTER_POINT);
            SetTextureWrap(data->visibleIds, TEXTURE_WRAP_CLAMP);

        }
    }

    MemFree(cellCounts);
    MemFree(cellToChunk);
    MemFree(chunkWriteCursor);
    MemFree(sortedIndices);

    const long long parameterBytes = (long long)data->parameters.width *
                                     data->parameters.height * sizeof(Vector4);
    meadow->lodDistance = style.lodDistance;
    meadow->midLodDistance = style.midLodDistance > 0.0f
                                 ? style.midLodDistance
                                 : (style.lodDistance > 12.0f ? style.lodDistance * 0.48f : 0.0f);
    meadow->drawDistance = style.drawDistance;
    meadow->shadowDistance = style.shadowDistance;
    meadow->noFocalLod = style.noFocalLod;
    meadow->alphaCutoff = style.alphaCutoff;
    meadow->ready = true;
    TraceLog(LOG_INFO, "MEADOW_PARAMETRIC: chunks=%d tufts=%d parameter_bytes=%lld atlas_columns=%d shared_atlas=1 canonical=%d compact=%d gpu_cull=%d gpu_blocks=%d immutable_templates=%d",
             meadow->chunkCount, count, parameterBytes, data->parameterColumns,
             data->canonical ? 1 : 0, data->compact ? 1 : 0, data->gpuCullReady ? 1 : 0,
             data->gpuCullReady ? data->gpuBlockCulling : 0, geometryLods + (data->fullCurveDistance > 0.0f));
    return true;

failed:
    if (cellCounts)
        MemFree(cellCounts);
    if (cellToChunk)
        MemFree(cellToChunk);
    if (chunkWriteCursor)
        MemFree(chunkWriteCursor);
    if (sortedIndices)
        MemFree(sortedIndices);
    NatureParametric_Destroy(meadow);
    if (meadow->chunks)
        MemFree(meadow->chunks);
    memset(meadow, 0, sizeof(*meadow));
    TraceLog(LOG_WARNING, "MEADOW_PARAMETRIC: initialization failed; preserving expanded mesh fallback");
    return false;
}

static void NatureParametric_BindReceivers(Shader shader, bool shadow)
{
    const int pass = shadow ? 1 : 0;
    const unsigned int textures[4] = {
        s_natureMacroTexture.id, s_natureInteractionTexture.id,
        shadow ? 0u : EnvShadow_GetShadowMap().id, shadow ? 0u : EnvShadow_GetStaticShadowMap().id};
    static const int units[4] = {1, 2, 4, 5};
    const int count = shadow ? 2 : 4;
    const unsigned int defaultTexId = rlGetTextureIdDefault();
    for (int i = 0; i < count; i++)
    {
        if (s_natureReceiverSamplerLoc[pass][i] < 0)
            continue;
        rlActiveTextureSlot(units[i]);
        rlEnableTexture(textures[i] ? textures[i] : defaultTexId);
        SetShaderValue(shader, s_natureReceiverSamplerLoc[pass][i], &units[i], SHADER_UNIFORM_INT);
    }
    const Texture2D waveTex = Nature_GetWindWaveTexture();
    const int waveEn = (waveTex.id != 0) ? 1 : 0;
    if (s_natureWindWaveEnabledLoc[pass] >= 0)
        SetShaderValue(shader, s_natureWindWaveEnabledLoc[pass], &waveEn, SHADER_UNIFORM_INT);
    if (s_natureWindWaveLoc[pass] >= 0)
    {
        int u7 = 7;
        rlActiveTextureSlot(u7);
        rlEnableTexture(waveTex.id ? waveTex.id : defaultTexId);
        SetShaderValue(shader, s_natureWindWaveLoc[pass], &u7, SHADER_UNIFORM_INT);
    }
    rlActiveTextureSlot(0);
    s_activeParametricMeadow = NULL;
    s_activeParametricPass = -1;
    s_activeParametricLod = -1;
    s_activeParametricCompact = -1;
    s_activeParametricIdsBound = false;
    s_activeParametricVao = 0;
}

static void NatureParametric_EndReceivers(void)
{
    if (s_activeParametricVao != 0)
    {
        rlDisableVertexArray();
        s_activeParametricVao = 0;
    }
    static const int usedUnits[7] = {0, 1, 2, 4, 5, 6, 7};
    for (int i = 0; i < 7; i++)
    {
        rlActiveTextureSlot(usedUnits[i]);
        rlDisableTexture();
    }
    rlActiveTextureSlot(0);
    s_activeParametricMeadow = NULL;
    s_activeParametricPass = -1;
    s_activeParametricLod = -1;
    s_activeParametricCompact = -1;
    s_activeParametricIdsBound = false;
}

static void NatureParametric_SortChunksFrontToBack(int *order, float *depth, int count)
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

    static const int gaps[6] = {132, 57, 23, 10, 4, 1};
    for (int g = 0; g < 6; g++)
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

// idPixels mirrors the GPU texture, including rows outside this frame's draw.
// Mark only changed spans while emitting IDs; no extra full-list hash pass.
static inline void NatureParametric_WriteIds(float *dst, const float *src,
                                             int start, int count, int *first, int *last)
{
    const size_t bytes = (size_t)count * sizeof(float);
    if (memcmp(dst + start, src, bytes) == 0) return;
    memcpy(dst + start, src, bytes);
    if (start < *first) *first = start;
    if (start + count - 1 > *last) *last = start + count - 1;
}

static void NatureParametric_PrepareVisible(MapMeadowSurface *meadow, Vector3 worldOffset,
                                            NatureMeadowView view, int visibleChunks)
{
    NatureParametricMeadow *data = meadow->parametric;
    // The caller already checked the view cache and refreshed chunk visibility.
    const Vector4 bands = view.bands;
    const Vector3 forward = NatureParametric_CameraForward();
    const Vector3 localEye = Vector3Subtract(camera.position, worldOffset);

    data->drawCount = data->gpuCullReady ? visibleChunks : 0;
    if (!data->gpuCullReady)
    {
        for (int chunk = 0; chunk < meadow->chunkCount; chunk++)
        {
            NatureTuftRange *range = &data->ranges[chunk];
            range->visibleCount[0] = 0;
            range->visibleCount[1] = 0;
            range->visibleCount[2] = 0;

            if (!meadow->chunks[chunk].visibleThisFrame)
                continue;

            const Vector3 localRel = Vector3Subtract(meadow->chunks[chunk].center, localEye);
            if (data->chunkDistCache)
                data->chunkDistCache[chunk] = Vector3Length(localRel);
            const float depth = localRel.x * forward.x + localRel.y * forward.y + localRel.z * forward.z;
            const int slot = data->drawCount++;
            data->drawOrder[slot] = chunk;
            data->drawDepth[slot] = depth;
        }
    }

    if (!data->gpuCullReady && data->nearFirst && data->drawCount > 1)
        NatureParametric_SortChunksFrontToBack(data->drawOrder, data->drawDepth, data->drawCount);

    data->prepared = true;
    data->preparedCamera = camera;
    data->preparedForward = forward;
    data->preparedOffset = worldOffset;
    data->preparedBands = bands;
    data->preparedWidth = GetScreenWidth();
    data->preparedHeight = GetScreenHeight();
    data->preparedQuality = GfxQuality_Get();
    data->preparedDrawDistance = meadow->drawDistance;
    if (!data->compact)
        return;

    // CPU-only early out; GPU culling owns its frustum and per-tuft visibility.
    if (data->drawCount <= 0 && !data->gpuCullReady)
    {
        data->bandBase[0] = data->bandBase[1] = data->bandBase[2] = 0;
        data->bandCount[0] = data->bandCount[1] = data->bandCount[2] = 0;
        return;
    }

    const float fadeEnd = view.drawDistance;
    const bool hasFade = (fadeEnd > 0.0f);
    const float fadeEndSq = fadeEnd * fadeEnd;

    if (data->gpuCullReady)
    {
        const float aspect = (GetScreenHeight() > 0) ? ((float)GetScreenWidth() / (float)GetScreenHeight()) : 1.0f;
        const Matrix matView = MatrixLookAt(Vector3Subtract(camera.position, worldOffset),
                                            Vector3Subtract(camera.target, worldOffset),
                                            camera.up);
        const double farPlane = (double)fmaxf(1000.0f, fadeEnd + 100.0f);
        Matrix matProj;
        if (camera.projection == CAMERA_ORTHOGRAPHIC)
        {
            const double top = (double)camera.fovy * 0.5;
            const double right = top * (double)aspect;
            matProj = MatrixOrtho(-right, right, -top, top, 0.0001, farPlane);
        }
        else
        {
            const double nearPlane = 0.05;
            const double top = nearPlane * tan((double)camera.fovy * 0.5 * (double)DEG2RAD);
            const double right = top * (double)aspect;
            matProj = MatrixFrustum(-right, right, -top, top, nearPlane, farPlane);
        }
        const Matrix vp = MatrixMultiply(matView, matProj);
        Vector4 planes[6] = {
            {vp.m3 + vp.m0, vp.m7 + vp.m4, vp.m11 + vp.m8, vp.m15 + vp.m12},
            {vp.m3 - vp.m0, vp.m7 - vp.m4, vp.m11 - vp.m8, vp.m15 - vp.m12},
            {vp.m3 + vp.m1, vp.m7 + vp.m5, vp.m11 + vp.m9, vp.m15 + vp.m13},
            {vp.m3 - vp.m1, vp.m7 - vp.m5, vp.m11 - vp.m9, vp.m15 - vp.m13},
            {vp.m3 + vp.m2, vp.m7 + vp.m6, vp.m11 + vp.m10, vp.m15 + vp.m14},
            {vp.m3 - vp.m2, vp.m7 - vp.m6, vp.m11 - vp.m10, vp.m15 - vp.m14},
        };
        for (int p = 0; p < 6; p++)
        {
            const float lenSq = planes[p].x * planes[p].x + planes[p].y * planes[p].y + planes[p].z * planes[p].z;
            if (lenSq > 1e-12f)
            {
                const float inv = 1.0f / sqrtf(lenSq);
                planes[p].x *= inv;
                planes[p].y *= inv;
                planes[p].z *= inv;
                planes[p].w *= inv;
            }
        }

        float curveDistance = 0.0f;
        if (data->fullCurveDistance > 0.0f && camera.projection == CAMERA_PERSPECTIVE)
        {
            const float zoom = tanf(22.5f * DEG2RAD) / tanf(fmaxf(camera.fovy, 1.0f) * 0.5f * DEG2RAD);
            curveDistance = data->fullCurveDistance * zoom * (float)GetScreenHeight() / 720.0f;
        }
        const int bandCount = data->fullCurveDistance > 0.0f ? 4 : 3;
        const unsigned int mask = data->gpuBlockCulling
            ? NatureParametric_GpuBandMask(data->gpuRootMinReach, data->gpuRootMax, localEye,
                                           planes, bands, fadeEnd, curveDistance)
            : (1u << bandCount) - 1u;
        for (int band = 0; band < bandCount; band++)
            data->bandCount[band] = (int)((mask >> band) & 1u);
        if (!mask)
            return; // No indirect draw will reference the previous frame's commands.

        unsigned int initCmds[4 * 5] = {0};
        for (int band = 0; band < bandCount; band++)
        {
            const int mesh = band == NATURE_CURVE_BAND ? NATURE_CURVE_TEMPLATE : band;
            initCmds[band * 5] = (unsigned int)data->templates[mesh].indexCount;
            data->bandBase[band] = (NATURE_GPU_TUFT_WORDS + band) * data->tuftCount;
        }
        const unsigned int outputs[] = {data->indirectSsbo, data->visibleIdsSsbo};
        rlvkShaderBuffersPrepareWrite(outputs, sizeof(outputs) / sizeof(outputs[0]));
        rlUpdateShaderBuffer(data->indirectSsbo, initCmds, (unsigned int)bandCount * 5u * sizeof(unsigned int), 0);

        unsigned int bandStride = (unsigned int)data->tuftCount;
        float drawDistSq = hasFade ? fadeEndSq : 0.0f;
        const float fadeStart = fadeEnd * 0.68f;
        float fadeStartSq = hasFade ? (fadeStart * fadeStart) : 0.0f;
        rlEnableShader(s_meadowCullProg);
        if (s_cullTuftCountLoc >= 0)
            rlSetUniform(s_cullTuftCountLoc, &data->tuftCount, RL_SHADER_UNIFORM_INT, 1);
        if (s_cullBandStrideLoc >= 0)
            rlSetUniform(s_cullBandStrideLoc, &bandStride, RL_SHADER_UNIFORM_UINT, 1);
        if (s_cullLodCamLoc >= 0)
            rlSetUniform(s_cullLodCamLoc, &localEye, RL_SHADER_UNIFORM_VEC3, 1);
        if (s_cullWorldOffsetLoc >= 0)
            rlSetUniform(s_cullWorldOffsetLoc, &worldOffset, RL_SHADER_UNIFORM_VEC3, 1);
        if (s_cullLodBandsLoc >= 0)
            rlSetUniform(s_cullLodBandsLoc, &bands, RL_SHADER_UNIFORM_VEC4, 1);
        if (s_cullDrawDistSqLoc >= 0)
            rlSetUniform(s_cullDrawDistSqLoc, &drawDistSq, RL_SHADER_UNIFORM_FLOAT, 1);
        if (s_cullFadeStartSqLoc >= 0)
            rlSetUniform(s_cullFadeStartSqLoc, &fadeStartSq, RL_SHADER_UNIFORM_FLOAT, 1);
        if (s_cullFrustumLoc >= 0)
            rlSetUniform(s_cullFrustumLoc, planes, RL_SHADER_UNIFORM_VEC4, 6);
        rlSetUniform(s_cullBlockCullingLoc, &data->gpuBlockCulling, RL_SHADER_UNIFORM_INT, 1);
        if (s_cullCurveRangeLoc >= 0)
            rlSetUniform(s_cullCurveRangeLoc, &curveDistance, RL_SHADER_UNIFORM_FLOAT, 1);
        rlBindShaderBuffer(data->tuftBoundsSsbo, 0);
        rlBindShaderBuffer(data->visibleIdsSsbo, 1);
        rlBindShaderBuffer(data->indirectSsbo, 2);
        const int groupCount = (data->tuftCount + NATURE_GPU_CULL_GROUP_SIZE - 1) / NATURE_GPU_CULL_GROUP_SIZE;
        rlComputeShaderDispatch((unsigned int)groupCount, 1u, 1u);
        rlDisableShader();
        // First submitted dispatch only. Keep GPU readback out of ordinary timings.
        if (!data->profileSampled) {
            data->profileSampled = true;
            const char *sample = MapProfile_Enabled() ? getenv("WUXING_PROFILE_MAP_INDIRECT") : NULL;
            if (sample && sample[0] == '1') {
                unsigned int commands[4 * 5] = {0};
                rlReadShaderBuffer(data->indirectSsbo, commands, bandCount * 5u * sizeof(unsigned int), 0);
                for (int band = 0; band < bandCount; ++band) {
                    if (!data->bandCount[band]) continue;
                    const unsigned int count = commands[band * 5 + 1];
                    TraceLog(LOG_INFO, "MAP_INDIRECT snapshot buffer=%u tufts=%d band=%d instances=%u indices=%u",
                             data->indirectSsbo, data->tuftCount, band, count, commands[band * 5]);
                }
            }
        }

        return;
    }

    NatureParametric_EnsureMacroScaleCache(data, worldOffset);

    const float thinStart = fadeEnd * 0.68f;
    const float thinStartSq = thinStart * thinStart;
    const float invThinSpanSq = (fadeEndSq > thinStartSq + 1.0f) ? (1.0f / (fadeEndSq - thinStartSq)) : 0.0f;

    const bool hasLodBands = (bands.y > 0.0f);
    const bool hasMidBand = (bands.x > 0.0f);
    const float midLow = bands.x - bands.z;
    const float midHigh = bands.x + bands.z;
    const float farLow = bands.y - bands.w;
    const float farHigh = bands.y + bands.w;
    const float invMidSpan = (bands.z > 1e-5f) ? (1.0f / (2.0f * bands.z)) : 0.0f;
    const float invFarSpan = (bands.w > 1e-5f) ? (1.0f / (2.0f * bands.w)) : 0.0f;

    const float lod0MaxD = hasMidBand ? fminf(midLow, farLow) : farLow;
    const float lod1MinD = midHigh;
    const float lod1MaxD = farLow;
    const float lod2MinD = farHigh;

    const float nearMinSq = (lod0MaxD > 0.0f) ? (lod0MaxD * lod0MaxD) : 0.0f;
    const float farMinSq = (farLow > 0.0f) ? (farLow * farLow) : 0.0f;
    const float farMaxSq = (farHigh > 0.0f) ? (farHigh * farHigh) : 0.0f;
    const float midInnerMinSq = (hasMidBand && lod1MinD > 0.0f) ? (lod1MinD * lod1MinD) : 0.0f;
    const float midInnerMaxSq = (hasMidBand && lod1MaxD > lod1MinD) ? (lod1MaxD * lod1MaxD) : -1.0f;

    int totalLodCounts[3] = {0, 0, 0};

    // PASS 1: Conservative chunk fast-path (matched to 0.35-Y metric + +-14% macro warp)
    // and zero-trig / zero-pow per-tuft classification for boundary chunks.
    const Vector3 *restrict roots = data->roots;
    const float *restrict ranks = data->ranks;
    const float *restrict macroScaleSq = data->macroScaleSq;
    unsigned char *restrict visLods = data->visibleLods;

    for (int idx = 0; idx < data->drawCount; idx++)
    {
        const int chunk = data->drawOrder[idx];
        NatureTuftRange *range = &data->ranges[chunk];
        const Vector3 c = meadow->chunks[chunk].center;
        const float cdx = c.x - localEye.x;
        const float cdy = (c.y - localEye.y) * 0.35f;
        const float cdz = c.z - localEye.z;
        const float scaledChunkDist = sqrtf(cdx * cdx + cdy * cdy + cdz * cdz);
        const float radius = meadow->chunks[chunk].radius;
        const float nearD = fmaxf(0.0f, scaledChunkDist - radius) * 0.86f;
        const float farD = (scaledChunkDist + radius) * 1.14f;

        if (hasFade && nearD >= fadeEnd)
            continue;

        const bool insideThinStart = (!hasFade || farD <= thinStart);
        if ((!hasLodBands || farD <= lod0MaxD) && insideThinStart)
        {
            range->visibleCount[0] = range->count;
            totalLodCounts[0] += range->count;
        }
        else if (hasMidBand && nearD >= lod1MinD && farD <= lod1MaxD && insideThinStart)
        {
            range->visibleCount[1] = range->count;
            totalLodCounts[1] += range->count;
        }
        else if (hasLodBands && nearD >= lod2MinD && insideThinStart)
        {
            range->visibleCount[2] = range->count;
            totalLodCounts[2] += range->count;
        }
        else
        {
            const int start = range->tuftOffset;
            const int end = start + range->count;
            int c0 = 0, c1 = 0, c2 = 0;

            for (int id = start; id < end; id++)
            {
                const float dx = roots[id].x - localEye.x;
                const float dy = (roots[id].y - localEye.y) * 0.35f;
                const float dz = roots[id].z - localEye.z;
                const float d2 = (dx * dx + dy * dy + dz * dz) * macroScaleSq[id];
                if (hasFade && d2 >= fadeEndSq)
                {
                    visLods[id] = 3;
                    continue;
                }
                const float rank = ranks[id];
                if (hasFade && d2 > thinStartSq)
                {
                    float thinT = (d2 - thinStartSq) * invThinSpanSq;
                    thinT = (thinT > 0.0f) ? ((thinT < 1.0f) ? thinT : 1.0f) : 0.0f;
                    // Fast exact-endpoint approximation of (1 - thinT)^1.20 (max err < 0.003, zero powf)
                    const float u = 1.0f - thinT;
                    const float keepProb = u * (1.0f - thinT * (0.22549634f + thinT * (-0.08436726f + thinT * 0.29590574f)));
                    if (rank > keepProb)
                    {
                        visLods[id] = 3;
                        continue;
                    }
                }
                const int lod = !hasLodBands
                                    ? 0
                                    : NatureParametric_SelectLodFast(d2, rank, hasMidBand,
                                                                     nearMinSq, farMinSq, farMaxSq,
                                                                     midInnerMinSq, midInnerMaxSq,
                                                                     midLow, invMidSpan,
                                                                     farLow, invFarSpan);
                visLods[id] = (unsigned char)lod;
                if (lod == 0)
                    c0++;
                else if (lod == 1)
                    c1++;
                else
                    c2++;
            }
            range->visibleCount[0] = c0;
            range->visibleCount[1] = c1;
            range->visibleCount[2] = c2;
            totalLodCounts[0] += c0;
            totalLodCounts[1] += c1;
            totalLodCounts[2] += c2;
        }
    }

    data->bandBase[0] = 0;
    data->bandCount[0] = totalLodCounts[0];
    data->bandBase[1] = totalLodCounts[0];
    data->bandCount[1] = totalLodCounts[1];
    data->bandBase[2] = totalLodCounts[0] + totalLodCounts[1];
    data->bandCount[2] = totalLodCounts[2];

    int writeHead[3] = {data->bandBase[0], data->bandBase[1], data->bandBase[2]};
    const float *restrict idFloats = data->idFloats;
    float *restrict idPixels = data->idPixels;
    int firstDirty = data->idPixelCount, lastDirty = -1;

    for (int idx = 0; idx < data->drawCount; idx++)
    {
        const int chunk = data->drawOrder[idx];
        NatureTuftRange *range = &data->ranges[chunk];
        range->visibleOffset[0] = writeHead[0];
        range->visibleOffset[1] = writeHead[1];
        range->visibleOffset[2] = writeHead[2];

        const int n0 = range->visibleCount[0];
        const int n1 = range->visibleCount[1];
        const int n2 = range->visibleCount[2];
        const int chunkTotal = range->count;
        if ((n0 | n1 | n2) == 0)
            continue;

        const int start = range->tuftOffset;
        if (n0 == chunkTotal || n1 == chunkTotal || n2 == chunkTotal)
        {
            const int lod = n0 == chunkTotal ? 0 : (n1 == chunkTotal ? 1 : 2);
            NatureParametric_WriteIds(idPixels, idFloats + start, writeHead[lod],
                                      chunkTotal, &firstDirty, &lastDirty);
            writeHead[lod] += chunkTotal;
        }
        else
        {
            const int end = start + chunkTotal;
            for (int id = start; id < end; id++)
            {
                const unsigned char lod = visLods[id];
                if (lod < 3)
                {
                    const int slot = writeHead[lod]++;
                    if (idPixels[slot] == idFloats[id]) continue;
                    idPixels[slot] = idFloats[id];
                    if (slot < firstDirty) firstDirty = slot;
                    if (slot > lastDirty) lastDirty = slot;
                }
            }
        }
    }

    const int totalSubmitted = totalLodCounts[0] + totalLodCounts[1] + totalLodCounts[2];
    const int uploadedBytes = Nature_UploadAtlasRange(data->visibleIds, idPixels,
        NATURE_VISIBLE_ID_ROW_TEXELS * 4, firstDirty, lastDirty);

    if (data->traceEnabled && data->visibleFrames++ % 120 == 0)
    {
        long long candidateInstances = 0, compactVertices = 0, candidateVertices = 0;
        for (int idx = 0; idx < data->drawCount; idx++)
        {
            const int chunk = data->drawOrder[idx];
            const float d = data->chunkDistCache[chunk];
            const float nearD = fmaxf(0.0f, d - meadow->chunks[chunk].radius);
            const float farD = d + meadow->chunks[chunk].radius;
            for (int lod = 0; lod < 3; lod++)
            {
                compactVertices += (long long)data->ranges[chunk].visibleCount[lod] * data->templates[lod].vertexCount;
                if (!NatureParametric_LodIntersectsSphere(lod, nearD, farD, bands))
                    continue;
                candidateInstances += data->ranges[chunk].count;
                candidateVertices += (long long)data->ranges[chunk].count * data->templates[lod].vertexCount;
            }
        }
        TraceLog(LOG_INFO, "MEADOW_SUBMISSION: tufts=%d submitted_visible=%d legacy_candidates=%lld vertices=%lld legacy_vertices=%lld id_upload_bytes=%d",
                 data->tuftCount, totalSubmitted, candidateInstances, compactVertices, candidateVertices, uploadedBytes);
    }
}

static void NatureParametric_DrawChunk(MapMeadowSurface *meadow, int chunk, int lod,
                                       Shader shader, Vector3 worldOffset, bool compactNow)
{
    NatureParametricMeadow *data = meadow->parametric;
    const int pass = (lod == 3) ? 1 : 0;
    const bool compact = (pass == 0 && compactNow);
    const int instanceCount = compact ? data->ranges[chunk].visibleCount[lod] : data->ranges[chunk].count;
    if (instanceCount <= 0)
        return;

    const NatureTuftTemplate *mesh = &data->templates[lod];
    const bool sameMeadowPass = (s_activeParametricMeadow == data &&
                                 s_activeParametricPass == pass &&
                                 s_activeParametricOffset.x == worldOffset.x &&
                                 s_activeParametricOffset.y == worldOffset.y &&
                                 s_activeParametricOffset.z == worldOffset.z);

    if (!sameMeadowPass)
    {
        Matrix model = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);
        Matrix mvp;
        if (lod == 3)
        {
            mvp = MatrixMultiply(model, EnvShadow_GetLightVP());
        }
        else
        {
            model = MatrixMultiply(model, rlGetMatrixTransform());
            mvp = MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection());
        }
        SetShaderValueMatrix(shader, shader.locs[SHADER_LOC_MATRIX_MVP], mvp);

        const Vector4 white = {1.0f, 1.0f, 1.0f, 1.0f};
        if (shader.locs[SHADER_LOC_COLOR_DIFFUSE] >= 0)
            SetShaderValue(shader, shader.locs[SHADER_LOC_COLOR_DIFFUSE], &white, SHADER_UNIFORM_VEC4);

        SetShaderValue(shader, s_natureWorldOffsetLoc[pass], &worldOffset, SHADER_UNIFORM_VEC3);
        int canonical = data->canonical ? 1 : 0;
        SetShaderValue(shader, s_natureCanonicalLoc[pass], &canonical, SHADER_UNIFORM_INT);
        SetShaderValue(shader, s_natureCanonicalBladesLoc[pass], &data->canonicalBlades, SHADER_UNIFORM_INT);

        s_activeParametricIdsBound = false;
        if (compact)
        {
            int idUnit = 6;
            rlActiveTextureSlot(idUnit);
            rlEnableTexture(data->visibleIds.id);
            SetShaderValue(shader, s_natureVisibleIdsLoc, &idUnit, SHADER_UNIFORM_INT);
            s_activeParametricIdsBound = true;
        }

        rlActiveTextureSlot(0);
        rlEnableTexture(data->parameters.id);
        int unit = 0;
        SetShaderValue(shader, s_natureParameterLoc[pass], &unit, SHADER_UNIFORM_INT);
        if (s_natureParameterColumnsLoc[pass] >= 0)
            SetShaderValue(shader, s_natureParameterColumnsLoc[pass], &data->parameterColumns, SHADER_UNIFORM_INT);
        if (pass == 0 && s_natureGpuIndirectLoc >= 0)
        {
            int gpuOff = 0;
            SetShaderValue(shader, s_natureGpuIndirectLoc, &gpuOff, SHADER_UNIFORM_INT);
        }

        s_activeParametricMeadow = data;
        s_activeParametricPass = pass;
        s_activeParametricOffset = worldOffset;
        s_activeParametricLod = -1;
        s_activeParametricCompact = -1;
    }
    else if (compact && !s_activeParametricIdsBound)
    {
        int idUnit = 6;
        rlActiveTextureSlot(idUnit);
        rlEnableTexture(data->visibleIds.id);
        SetShaderValue(shader, s_natureVisibleIdsLoc, &idUnit, SHADER_UNIFORM_INT);
        rlActiveTextureSlot(0);
        s_activeParametricIdsBound = true;
    }

    int compactValue = compact ? 1 : 0;
    if (s_activeParametricLod != lod || s_activeParametricCompact != compactValue)
    {
        if (pass == 0)
            SetShaderValue(shader, s_natureTuftLodLevelLoc, &lod, SHADER_UNIFORM_INT);
        int bladeCount = mesh->blades;
        SetShaderValue(shader, s_natureBladeCountLoc[pass], &bladeCount, SHADER_UNIFORM_INT);
        SetShaderValue(shader, s_natureGeometryLodLoc[pass], &lod, SHADER_UNIFORM_INT);
        if (s_natureWindFieldDetailLoc[pass] >= 0)
        {
            int windDetail = (lod == 0 && GfxQuality_Get() >= GFX_MED) ? 1 : 0;
            SetShaderValue(shader, s_natureWindFieldDetailLoc[pass], &windDetail, SHADER_UNIFORM_INT);
        }
        if (s_natureCompactLoc[pass] >= 0)
            SetShaderValue(shader, s_natureCompactLoc[pass], &compactValue, SHADER_UNIFORM_INT);
        s_activeParametricLod = lod;
        s_activeParametricCompact = compactValue;
    }

    if (!(data->canonical && compact))
    {
        SetShaderValue(shader, s_natureBladeOffsetLoc[pass], &data->ranges[chunk].offset[lod], SHADER_UNIFORM_INT);
        SetShaderValue(shader, s_natureTuftOffsetLoc[pass], &data->ranges[chunk].tuftOffset, SHADER_UNIFORM_INT);
    }
    if (compact)
        SetShaderValue(shader, s_natureVisibleOffsetLoc, &data->ranges[chunk].visibleOffset[lod], SHADER_UNIFORM_INT);

    if (s_activeParametricVao != mesh->vao)
    {
        rlEnableVertexArray(mesh->vao);
        s_activeParametricVao = mesh->vao;
    }
    rlDrawVertexArrayElementsInstanced(0, mesh->indexCount, NULL, instanceCount);
}

static void NatureParametric_DrawBand(MapMeadowSurface *meadow, int band, Shader shader,
                                      Vector3 worldOffset)
{
    NatureParametricMeadow *data = meadow->parametric;
    // Both near meshes use identical blade selection, wind, shading and width.
    const int lod = band == NATURE_CURVE_BAND ? 0 : band;
    const int instanceCount = data->bandCount[band];
    if (instanceCount <= 0)
        return;

    const NatureTuftTemplate *mesh = &data->templates[band == NATURE_CURVE_BAND ? NATURE_CURVE_TEMPLATE : band];
    const bool sameMeadowPass = (s_activeParametricMeadow == data &&
                                 s_activeParametricPass == 0 &&
                                 s_activeParametricOffset.x == worldOffset.x &&
                                 s_activeParametricOffset.y == worldOffset.y &&
                                 s_activeParametricOffset.z == worldOffset.z);

    if (!sameMeadowPass)
    {
        Matrix model = MatrixTranslate(worldOffset.x, worldOffset.y, worldOffset.z);
        model = MatrixMultiply(model, rlGetMatrixTransform());
        const Matrix mvp = MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection());
        SetShaderValueMatrix(shader, shader.locs[SHADER_LOC_MATRIX_MVP], mvp);

        const Vector4 white = {1.0f, 1.0f, 1.0f, 1.0f};
        if (shader.locs[SHADER_LOC_COLOR_DIFFUSE] >= 0)
            SetShaderValue(shader, shader.locs[SHADER_LOC_COLOR_DIFFUSE], &white, SHADER_UNIFORM_VEC4);

        SetShaderValue(shader, s_natureWorldOffsetLoc[0], &worldOffset, SHADER_UNIFORM_VEC3);
        int canonical = 1, compactValue = 1;
        SetShaderValue(shader, s_natureCanonicalLoc[0], &canonical, SHADER_UNIFORM_INT);
        SetShaderValue(shader, s_natureCanonicalBladesLoc[0], &data->canonicalBlades, SHADER_UNIFORM_INT);
        if (s_natureCompactLoc[0] >= 0)
            SetShaderValue(shader, s_natureCompactLoc[0], &compactValue, SHADER_UNIFORM_INT);

        int idUnit = 6;
        rlActiveTextureSlot(idUnit);
        rlEnableTexture(data->visibleIds.id);
        SetShaderValue(shader, s_natureVisibleIdsLoc, &idUnit, SHADER_UNIFORM_INT);
        s_activeParametricIdsBound = true;

        if (s_natureGpuIndirectLoc >= 0)
        {
            int gpuOn = data->gpuCullReady ? 1 : 0;
            SetShaderValue(shader, s_natureGpuIndirectLoc, &gpuOn, SHADER_UNIFORM_INT);
        }
        if (data->gpuCullReady)
            rlBindShaderBuffer(data->visibleIdsSsbo, 0);

        rlActiveTextureSlot(0);
        rlEnableTexture(data->parameters.id);
        int unit = 0;
        SetShaderValue(shader, s_natureParameterLoc[0], &unit, SHADER_UNIFORM_INT);
        if (s_natureParameterColumnsLoc[0] >= 0)
            SetShaderValue(shader, s_natureParameterColumnsLoc[0], &data->parameterColumns, SHADER_UNIFORM_INT);

        s_activeParametricMeadow = data;
        s_activeParametricPass = 0;
        s_activeParametricOffset = worldOffset;
        s_activeParametricLod = -1;
        s_activeParametricCompact = 1;
    }

    if (s_activeParametricLod != lod || s_activeParametricCompact != 1)
    {
        SetShaderValue(shader, s_natureTuftLodLevelLoc, &lod, SHADER_UNIFORM_INT);
        int bladeCount = mesh->blades;
        SetShaderValue(shader, s_natureBladeCountLoc[0], &bladeCount, SHADER_UNIFORM_INT);
        SetShaderValue(shader, s_natureGeometryLodLoc[0], &lod, SHADER_UNIFORM_INT);
        if (s_natureWindFieldDetailLoc[0] >= 0)
        {
            int windDetail = (lod == 0 && GfxQuality_Get() >= GFX_MED) ? 1 : 0;
            SetShaderValue(shader, s_natureWindFieldDetailLoc[0], &windDetail, SHADER_UNIFORM_INT);
        }
        if (s_natureCompactLoc[0] >= 0 && s_activeParametricCompact != 1)
        {
            int compactValue = 1;
            SetShaderValue(shader, s_natureCompactLoc[0], &compactValue, SHADER_UNIFORM_INT);
        }
        s_activeParametricLod = lod;
        s_activeParametricCompact = 1;
    }

    int bandBase = data->bandBase[band];
    SetShaderValue(shader, s_natureVisibleOffsetLoc, &bandBase, SHADER_UNIFORM_INT);

    if (s_activeParametricVao != mesh->vao)
    {
        rlEnableVertexArray(mesh->vao);
        s_activeParametricVao = mesh->vao;
    }
    if (data->gpuCullReady)
        rlvkDrawVertexArrayElementsIndirect(data->indirectSsbo, (unsigned int)(band * 20));
    else
        rlDrawVertexArrayElementsInstanced(0, mesh->indexCount, NULL, instanceCount);
}

// ============================================================================
// PARAMETRIC MEADOW VELOCITY PASS (TAA Vegetation Motion Vectors)
// ============================================================================
static Shader s_natureVelShader = {0};
static unsigned int s_natureVelShaderId = 0;
static int s_natureVelCurrVpLoc = -1, s_natureVelPrevVpLoc = -1;
static int s_natureVelPrevTimeLoc = -1;
static int s_natureVelPrevInterMapLoc = -1, s_natureVelPrevInterCenterLoc = -1, s_natureVelPrevInterEnLoc = -1;
static int s_natureVelParamLoc = -1, s_natureVelParamColsLoc = -1;
static int s_natureVelBladeCountLoc = -1, s_natureVelCanonicalLoc = -1, s_natureVelCanonicalBladesLoc = -1;
static int s_natureVelGeomLodLoc = -1, s_natureVelWorldOffLoc = -1, s_natureVelCompactLoc = -1;
static int s_natureVelWindDetailLoc = -1, s_natureVelTuftBandsLoc = -1, s_natureVelTuftLodLoc = -1;
static int s_natureVelTuftCamLoc = -1, s_natureVelFadeLoc = -1;
static int s_natureVelVisIdsLoc = -1, s_natureVelVisOffLoc = -1, s_natureVelGpuIndLoc = -1;
static int s_natureVelBladeOffLoc = -1, s_natureVelTuftOffLoc = -1;
static int s_natureVelWindCacheLoc = -1, s_natureVelInterMapLoc = -1;
static int s_natureVelWaveLoc = -1, s_natureVelWaveEnLoc = -1;

static Shader NatureParametric_VelShader(void)
{
    if (s_natureVelShader.id == 0 || s_natureVelShaderId != s_natureVelShader.id)
    {
        if (s_natureVelShader.id == 0)
        {
            const char *vs = rlvkDrawVertexArrayElementsIndirect != NULL
                ? "maps/toolkit/shaders/nature_velocity_parametric.vs"
                : "maps/toolkit/shaders/nature_velocity_parametric_gl.vs";
            s_natureVelShader = ResourceManager_LoadShader(vs, "maps/toolkit/shaders/nature_velocity.fs");
        }
        if (s_natureVelShader.id == 0 || !s_natureVelShader.locs || s_natureVelShader.id == rlGetShaderIdDefault())
        {
            s_natureVelShader = (Shader){0};
            return s_natureVelShader;
        }

        s_natureVelCurrVpLoc = GetShaderLocation(s_natureVelShader, "u_currViewProjNoJitter");
        s_natureVelPrevVpLoc = GetShaderLocation(s_natureVelShader, "u_prevViewProjNoJitter");
        s_natureVelPrevTimeLoc = GetShaderLocation(s_natureVelShader, "u_prevTime");
        s_natureVelPrevInterMapLoc = GetShaderLocation(s_natureVelShader, "u_prevInteractionMap");
        s_natureVelPrevInterCenterLoc = GetShaderLocation(s_natureVelShader, "u_prevInteractionCenter");
        s_natureVelPrevInterEnLoc = GetShaderLocation(s_natureVelShader, "u_prevInteractionEnabled");
        s_natureVelParamLoc = GetShaderLocation(s_natureVelShader, "u_bladeParameters");
        s_natureVelParamColsLoc = GetShaderLocation(s_natureVelShader, "u_bladeParameterColumns");
        s_natureVelBladeCountLoc = GetShaderLocation(s_natureVelShader, "u_bladesPerTuft");
        s_natureVelCanonicalLoc = GetShaderLocation(s_natureVelShader, "u_canonicalBladeData");
        s_natureVelCanonicalBladesLoc = GetShaderLocation(s_natureVelShader, "u_canonicalBlades");
        s_natureVelGeomLodLoc = GetShaderLocation(s_natureVelShader, "u_geometryLod");
        s_natureVelWorldOffLoc = GetShaderLocation(s_natureVelShader, "u_worldOffset");
        s_natureVelCompactLoc = GetShaderLocation(s_natureVelShader, "u_compactTuftSubmission");
        s_natureVelWindDetailLoc = GetShaderLocation(s_natureVelShader, "u_windFieldDetail");
        s_natureVelTuftBandsLoc = GetShaderLocation(s_natureVelShader, "u_tuftLodBands");
        s_natureVelTuftLodLoc = GetShaderLocation(s_natureVelShader, "u_tuftLodLevel");
        s_natureVelTuftCamLoc = GetShaderLocation(s_natureVelShader, "u_tuftLodCamera");
        s_natureVelFadeLoc = GetShaderLocation(s_natureVelShader, "u_tuftFadeRange");
        s_natureVelVisIdsLoc = GetShaderLocation(s_natureVelShader, "u_visibleTuftIds");
        s_natureVelVisOffLoc = GetShaderLocation(s_natureVelShader, "u_visibleTuftOffset");
        s_natureVelGpuIndLoc = GetShaderLocation(s_natureVelShader, "u_gpuIndirect");
        s_natureVelBladeOffLoc = GetShaderLocation(s_natureVelShader, "u_bladeOffset");
        s_natureVelTuftOffLoc = GetShaderLocation(s_natureVelShader, "u_chunkTuftOffset");
        s_natureVelWindCacheLoc = GetShaderLocation(s_natureVelShader, "u_windCacheMap");
        s_natureVelInterMapLoc = GetShaderLocation(s_natureVelShader, "u_interactionMap");
        s_natureVelWaveLoc = GetShaderLocation(s_natureVelShader, "u_windWaveMap");
        s_natureVelWaveEnLoc = GetShaderLocation(s_natureVelShader, "u_windWaveEnabled");
        s_natureVelShader.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(s_natureVelShader, "vertexPosition");
        s_natureVelShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s_natureVelShader, "mvp");
        (void)Nature_GetCachedLocs(s_natureVelShader);
        s_natureVelShaderId = s_natureVelShader.id;
    }
    return s_natureVelShader;
}

static void NatureParametric_DrawVelocity(const NatureVelMeadowEntry *entry,
                                          Matrix currVP, Matrix prevVP)
{
    if (!entry || !entry->meadow || !entry->meadow->ready || !entry->meadow->parametric)
        return;
    Shader shader = NatureParametric_VelShader();
    if (shader.id == 0 || shader.id == rlGetShaderIdDefault() || !shader.locs)
        return;

    MapMeadowSurface *meadow = entry->meadow;
    NatureParametricMeadow *data = meadow->parametric;

    Nature_BeginWindReceiverShader(shader);
    Nature_UpdateShader(shader, entry->time, entry->windDirection, entry->windStrength,
                        meadow->textured, meadow->alphaCutoff, NATURE_WIND_RESPONSE_GRASS);

    if (s_natureVelCurrVpLoc >= 0) SetShaderValueMatrix(shader, s_natureVelCurrVpLoc, currVP);
    if (s_natureVelPrevVpLoc >= 0) SetShaderValueMatrix(shader, s_natureVelPrevVpLoc, prevVP);
    if (s_natureVelPrevTimeLoc >= 0) SetShaderValue(shader, s_natureVelPrevTimeLoc, &entry->prevTime, SHADER_UNIFORM_FLOAT);

    const unsigned int defTex = rlGetTextureIdDefault();
    if (s_natureVelWindCacheLoc >= 0)
    {
        int u1 = 1;
        rlActiveTextureSlot(u1);
        rlEnableTexture(s_natureMacroTexture.id ? s_natureMacroTexture.id : defTex);
        SetShaderValue(shader, s_natureVelWindCacheLoc, &u1, SHADER_UNIFORM_INT);
    }
    if (s_natureVelInterMapLoc >= 0)
    {
        int u2 = 2;
        rlActiveTextureSlot(u2);
        rlEnableTexture(s_natureInteractionTexture.id ? s_natureInteractionTexture.id : defTex);
        SetShaderValue(shader, s_natureVelInterMapLoc, &u2, SHADER_UNIFORM_INT);
    }
    int prevInterEn = s_naturePrevInteractionReady ? 1 : 0;
    if (s_natureVelPrevInterEnLoc >= 0)
        SetShaderValue(shader, s_natureVelPrevInterEnLoc, &prevInterEn, SHADER_UNIFORM_INT);
    if (s_natureVelPrevInterCenterLoc >= 0)
        SetShaderValue(shader, s_natureVelPrevInterCenterLoc, &s_naturePrevInteractionCenter, SHADER_UNIFORM_VEC2);
    if (s_natureVelPrevInterMapLoc >= 0)
    {
        int u3 = 3;
        rlActiveTextureSlot(u3);
        rlEnableTexture(s_naturePrevInteractionReady ? Nature_PreviousInteractionId() : defTex);
        SetShaderValue(shader, s_natureVelPrevInterMapLoc, &u3, SHADER_UNIFORM_INT);
    }
    {
        const Texture2D waveTex = Nature_GetWindWaveTexture();
        const int waveEn = (waveTex.id != 0) ? 1 : 0;
        if (s_natureVelWaveEnLoc >= 0)
            SetShaderValue(shader, s_natureVelWaveEnLoc, &waveEn, SHADER_UNIFORM_INT);
        if (s_natureVelWaveLoc >= 0)
        {
            int u7 = 7;
            rlActiveTextureSlot(u7);
            rlEnableTexture(waveTex.id ? waveTex.id : defTex);
            SetShaderValue(shader, s_natureVelWaveLoc, &u7, SHADER_UNIFORM_INT);
        }
    }

    if (s_natureVelTuftBandsLoc >= 0) SetShaderValue(shader, s_natureVelTuftBandsLoc, &entry->tuftBands, SHADER_UNIFORM_VEC4);
    if (s_natureVelTuftCamLoc >= 0)   SetShaderValue(shader, s_natureVelTuftCamLoc, &entry->camPos, SHADER_UNIFORM_VEC3);
    if (s_natureVelFadeLoc >= 0)      SetShaderValue(shader, s_natureVelFadeLoc, &entry->fadeRange, SHADER_UNIFORM_VEC2);
    if (s_natureVelWorldOffLoc >= 0)  SetShaderValue(shader, s_natureVelWorldOffLoc, &entry->worldOffset, SHADER_UNIFORM_VEC3);

    Matrix model = MatrixTranslate(entry->worldOffset.x, entry->worldOffset.y, entry->worldOffset.z);
    model = MatrixMultiply(model, rlGetMatrixTransform());
    Matrix mvp = MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection());
    SetShaderValueMatrix(shader, shader.locs[SHADER_LOC_MATRIX_MVP], mvp);

    int canonical = data->canonical ? 1 : 0;
    if (s_natureVelCanonicalLoc >= 0) SetShaderValue(shader, s_natureVelCanonicalLoc, &canonical, SHADER_UNIFORM_INT);
    if (s_natureVelCanonicalBladesLoc >= 0) SetShaderValue(shader, s_natureVelCanonicalBladesLoc, &data->canonicalBlades, SHADER_UNIFORM_INT);
    if (s_natureVelParamColsLoc >= 0) SetShaderValue(shader, s_natureVelParamColsLoc, &data->parameterColumns, SHADER_UNIFORM_INT);

    rlActiveTextureSlot(0);
    rlEnableTexture(data->parameters.id);
    int u0 = 0;
    if (s_natureVelParamLoc >= 0) SetShaderValue(shader, s_natureVelParamLoc, &u0, SHADER_UNIFORM_INT);

    rlDisableBackfaceCulling();

    // Draw near & mid animated bands (LOD 0 + curve band + LOD 1); distant LOD 2 is sub-pixel sway.
    if (entry->bandBatched && data->canonical)
    {
        int compactVal = 1;
        if (s_natureVelCompactLoc >= 0) SetShaderValue(shader, s_natureVelCompactLoc, &compactVal, SHADER_UNIFORM_INT);
        int u6 = 6;
        rlActiveTextureSlot(u6);
        rlEnableTexture(data->visibleIds.id);
        if (s_natureVelVisIdsLoc >= 0) SetShaderValue(shader, s_natureVelVisIdsLoc, &u6, SHADER_UNIFORM_INT);
        int gpuOn = data->gpuCullReady ? 1 : 0;
        if (s_natureVelGpuIndLoc >= 0) SetShaderValue(shader, s_natureVelGpuIndLoc, &gpuOn, SHADER_UNIFORM_INT);
        if (data->gpuCullReady) rlBindShaderBuffer(data->visibleIdsSsbo, 0);
        rlActiveTextureSlot(0);

        // Draw near animated bands (LOD 0 + curve band) where blade sway spans > 0.5 px;
        // mid/far sub-pixel blades rely on analytical camera reprojection + YCoCg clipping.
        const int bands[2] = {0, NATURE_CURVE_BAND};
        unsigned int activeVao = 0;
        for (int b = 0; b < 2; ++b)
        {
            const int band = bands[b];
            const int count = data->bandCount[band];
            if (count <= 0) continue;
            const int lod = (band == NATURE_CURVE_BAND) ? 0 : band;
            const NatureTuftTemplate *mesh = &data->templates[band == NATURE_CURVE_BAND ? NATURE_CURVE_TEMPLATE : band];
            if (s_natureVelTuftLodLoc >= 0) SetShaderValue(shader, s_natureVelTuftLodLoc, &lod, SHADER_UNIFORM_INT);
            int blades = mesh->blades;
            if (s_natureVelBladeCountLoc >= 0) SetShaderValue(shader, s_natureVelBladeCountLoc, &blades, SHADER_UNIFORM_INT);
            if (s_natureVelGeomLodLoc >= 0) SetShaderValue(shader, s_natureVelGeomLodLoc, &lod, SHADER_UNIFORM_INT);
            if (s_natureVelWindDetailLoc >= 0)
            {
                int wd = (lod == 0 && GfxQuality_Get() >= GFX_MED) ? 1 : 0;
                SetShaderValue(shader, s_natureVelWindDetailLoc, &wd, SHADER_UNIFORM_INT);
            }
            int bandBase = data->bandBase[band];
            if (s_natureVelVisOffLoc >= 0) SetShaderValue(shader, s_natureVelVisOffLoc, &bandBase, SHADER_UNIFORM_INT);
            if (activeVao != mesh->vao)
            {
                rlEnableVertexArray(mesh->vao);
                activeVao = mesh->vao;
            }
            if (data->gpuCullReady)
                rlvkDrawVertexArrayElementsIndirect(data->indirectSsbo, (unsigned int)(band * 20));
            else
                rlDrawVertexArrayElementsInstanced(0, mesh->indexCount, NULL, count);
        }
        if (activeVao != 0) rlDisableVertexArray();
    }
    else
    {
        int gpuOff = 0;
        if (s_natureVelGpuIndLoc >= 0) SetShaderValue(shader, s_natureVelGpuIndLoc, &gpuOff, SHADER_UNIFORM_INT);
        int compactVal = entry->compactNow ? 1 : 0;
        if (s_natureVelCompactLoc >= 0) SetShaderValue(shader, s_natureVelCompactLoc, &compactVal, SHADER_UNIFORM_INT);
        if (entry->compactNow)
        {
            int u6 = 6;
            rlActiveTextureSlot(u6);
            rlEnableTexture(data->visibleIds.id);
            if (s_natureVelVisIdsLoc >= 0) SetShaderValue(shader, s_natureVelVisIdsLoc, &u6, SHADER_UNIFORM_INT);
            rlActiveTextureSlot(0);
        }
        unsigned int activeVao = 0;
        for (int c = 0; c < meadow->chunkCount; ++c)
        {
            if (!meadow->chunks[c].visibleThisFrame) continue;
            for (int lod = 0; lod < 2; ++lod)
            {
                int count = entry->compactNow ? data->ranges[c].visibleCount[lod] : data->ranges[c].count;
                if (count <= 0) continue;
                const NatureTuftTemplate *mesh = &data->templates[lod];
                if (s_natureVelTuftLodLoc >= 0) SetShaderValue(shader, s_natureVelTuftLodLoc, &lod, SHADER_UNIFORM_INT);
                int blades = mesh->blades;
                if (s_natureVelBladeCountLoc >= 0) SetShaderValue(shader, s_natureVelBladeCountLoc, &blades, SHADER_UNIFORM_INT);
                if (s_natureVelGeomLodLoc >= 0) SetShaderValue(shader, s_natureVelGeomLodLoc, &lod, SHADER_UNIFORM_INT);
                if (s_natureVelWindDetailLoc >= 0)
                {
                    int wd = (lod == 0 && GfxQuality_Get() >= GFX_MED) ? 1 : 0;
                    SetShaderValue(shader, s_natureVelWindDetailLoc, &wd, SHADER_UNIFORM_INT);
                }
                if (!(data->canonical && entry->compactNow))
                {
                    if (s_natureVelBladeOffLoc >= 0) SetShaderValue(shader, s_natureVelBladeOffLoc, &data->ranges[c].offset[lod], SHADER_UNIFORM_INT);
                    if (s_natureVelTuftOffLoc >= 0) SetShaderValue(shader, s_natureVelTuftOffLoc, &data->ranges[c].tuftOffset, SHADER_UNIFORM_INT);
                }
                if (entry->compactNow && s_natureVelVisOffLoc >= 0)
                    SetShaderValue(shader, s_natureVelVisOffLoc, &data->ranges[c].visibleOffset[lod], SHADER_UNIFORM_INT);
                if (activeVao != mesh->vao)
                {
                    rlEnableVertexArray(mesh->vao);
                    activeVao = mesh->vao;
                }
                rlDrawVertexArrayElementsInstanced(0, mesh->indexCount, NULL, count);
            }
        }
        if (activeVao != 0) rlDisableVertexArray();
    }

    static const int usedUnits[6] = {0, 1, 2, 3, 6, 7};
    for (int u = 0; u < 6; ++u)
    {
        rlActiveTextureSlot(usedUnits[u]);
        rlDisableTexture();
    }
    rlActiveTextureSlot(0);
    rlEnableBackfaceCulling();
    Nature_EndWindReceiverShader();
}
