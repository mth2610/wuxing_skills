// Batched, shader-driven meadow/flower/water surfaces. All geometry is built
// once at map init and submitted as a small number of opaque draw calls.

#include <limits.h>
#include "maps/toolkit/map_shadow_world.h"

static Shader s_natureOpaqueShader = {0};
static Shader s_natureCutoutShader = {0};
static Shader s_natureShadowShader = {0};
static Shader s_flowerShadowShader = {0};
static Shader s_waterShader = {0};
static bool s_natureOpaqueShaderReady = false;
static bool s_natureCutoutShaderReady = false;
static bool s_natureShadowShaderReady = false;
static bool s_flowerShadowShaderReady = false;
static bool s_waterShaderReady = false;
static Texture2D s_defaultCausticTex = {0};

static int s_waterLocTime = -1;
static int s_waterLocWaveHeight = -1;
static int s_waterLocWaveScale = -1;
static int s_waterLocWaveSpeed = -1;
static int s_waterLocDetailScale = -1;
static int s_waterLocDetailStrength = -1;
static int s_waterLocFlowVelocity = -1;
static int s_waterLocWaterShape = -1;
static int s_waterLocOceanMode = -1;
static int s_waterLocSurfStrength = -1;
static int s_waterLocShoreFieldIsSdf = -1;
static int s_waterLocHorizonFade = -1;
static int s_waterLocMinAlpha = -1;
static int s_waterLocOpacityScale = -1;
static int s_waterLocReflectScale = -1;
static int s_waterLocUniformDepth = -1;
static int s_waterLocReflectionUV = -1;
static int s_waterLocBankReflect = -1;
static int s_waterLocLightDir = -1;
static int s_waterLocLightColor = -1;
static int s_waterLocAmbientColor = -1;
static int s_waterLocHazeColor = -1;
static int s_waterLocNightFactor = -1;
static int s_waterLocViewPos = -1;
static int s_waterLocMaxDepth = -1;
static int s_waterLocAbsorption = -1;
static int s_waterLocDeepColor = -1;
static int s_waterLocShallowColor = -1;
static int s_waterLocFoamColor = -1;
static int s_waterLocScatterColor = -1;
static int s_waterLocScatterCoeff = -1;
static int s_waterLocCausticsStrength = -1;
static int s_waterLocCausticsScale = -1;
static int s_waterLocFoamThreshold = -1;
static int s_waterLocGfxDebugView = -1;
static int s_waterLocGfxDebugFlags = -1;
static int s_waterLocCausticTex = -1;
static int s_waterLocCameraDepthTex = -1;
static int s_waterLocSsrTex = -1;
static int s_waterLocSsrEnabled = -1;
static int s_waterLocHasDepthTex = -1;
static int s_waterLocModelPos = -1;
static int s_waterLocResolution = -1;
static int s_waterLocInteractor = -1;
static int s_waterLocVelocity = -1;
static int s_waterLocRadius = -1;
static int s_waterLocRippleRings[MAX_WATER_RIPPLES] = {-1, -1, -1, -1, -1, -1, -1, -1};
static int s_waterLocRippleParams[MAX_WATER_RIPPLES] = {-1, -1, -1, -1, -1, -1, -1, -1};
static int s_waterLocRippleRingsArray = -1;
static int s_waterLocRippleParamsArray = -1;
static int s_waterLocObstacles[MAX_WATER_OBSTACLES] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
static int s_waterLocWaveFieldTex = -1;
static int s_waterLocWaveFieldEnabled = -1;
static int s_waterLocSweBounds = -1;
static int s_waterLocLakeRadii = -1;
static int s_waterLocLakeSeed = -1;
static int s_waterLocFlowFieldTex = -1;
static int s_waterLocFlowFieldEnabled = -1;
static int s_waterLocRain = -1;
static int s_waterLocRainRise = -1;
static int s_waterLocWaveNormalTex = -1;
static int s_waterLocShadowSpotsArray = -1;
static int s_waterLocShadowSpots[MAX_WATER_SHADOW_SPOTS] = {-1, -1, -1, -1};

typedef struct WaterShadowLocs
{
    int locShadowMap;
    int locStaticShadowMap;
    int locShadowEnabled;
    int locShadowFilterQuality;
    int locShadowThinFeatureBoost;
    int locStaticShadowEnabled;
    int locLightVP;
    int locShadowTexel;
    int locStaticLightVP;
    int locStaticShadowTexel;
    int locShadowMetrics;
    int locMeadowShadowFade;
} WaterShadowLocs;

static WaterShadowLocs s_waterShadowLocs = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
static WaterShadowLocs s_bedShadowLocs = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
static Texture2D s_waterWaveNormalTex = {0};

static Shader s_waterBedShader = {0};
static bool s_waterBedShaderReady = false;
static int s_bedLocTime = -1;
static int s_bedLocWaterHeight = -1;
static int s_bedLocLightDir = -1;
static int s_bedLocLightColor = -1;
static int s_bedLocAmbientColor = -1;
static int s_bedLocViewPos = -1;
static int s_bedLocCausticsStrength = -1;
static int s_bedLocCausticsScale = -1;
static int s_bedLocAbsorption = -1;
static int s_bedLocDeepColor = -1;
static int s_bedLocShallowColor = -1;
static int s_bedLocCausticTex = -1;
static int s_bedLocWaveFieldTex = -1;
static int s_bedLocWaveBounds = -1;
static int s_bedLocRefraction = -1;
static int s_bedLocModelPos = -1;

#define NATURE_INTERACTION_RESOLUTION 64
#define NATURE_INTERACTION_PIXEL_COUNT \
    (NATURE_INTERACTION_RESOLUTION * NATURE_INTERACTION_RESOLUTION)
static const float kNatureInteractionWorldSize = 18.0f;
static const float kNatureInteractionMaxBend = 0.55f;
static const float kNatureWindReferenceSpeed = 1.7f;
// Local airflow uses stronger canopy compliance than broad ambient wind.
// Both analytic impacts and spatial fields retain the existing 0.55 m cap.
static const float kNatureWindBendPerMps = 0.10f;
// Shared interaction field represents grass canopy, not the airborne source.
static const float kNatureWindSampleHeight = 0.25f;
static Texture2D s_natureInteractionTexture = {0};
static Texture2D s_naturePrevInteractionTexture = {0};
// Only swap the two GPU targets when the combined field actually changes.
// On a throttled/idle frame both velocity samplers reference the same image.
static bool s_natureInteractionSwapped = false;
static Vector2 s_lastInteractorXZ = {0};
static bool s_hasLastInteractorXZ = false;

static inline unsigned int Nature_PreviousInteractionId(void)
{
    return s_natureInteractionSwapped ? s_naturePrevInteractionTexture.id
                                      : s_natureInteractionTexture.id;
}
static Vector2 s_naturePrevInteractionCenter = {0};
static bool s_naturePrevInteractionReady = false;
static Color s_natureInteractionPixels[NATURE_INTERACTION_PIXEL_COUNT];
static Color s_natureInteractionScratch[NATURE_INTERACTION_PIXEL_COUNT];
// Float-backed normalized bend [0..1] prevents high-FPS uint8 truncation snap-back.
static float s_natureInteractionBend[NATURE_INTERACTION_PIXEL_COUNT];
static float s_natureInteractionBendScratch[NATURE_INTERACTION_PIXEL_COUNT];
static Vector2 s_natureWindAccum[NATURE_INTERACTION_PIXEL_COUNT];
static bool s_natureInteractionUploadValid = false;
static bool s_natureInteractionDirty = false;
static bool s_natureInteractionScrolled = false;
static bool s_natureInteractionHasData = false;
static bool s_natureWindAccumDirty = false;
static bool s_natureLastUploadHadWind = false;
static bool s_natureInteractorAddedThisFrame = false;
static float s_natureInteractionUploadTimer = 0.0f;

// Active dirty bounding boxes so idle/localized frames avoid scanning all 4096 cells
static int s_natureActiveMinX = NATURE_INTERACTION_RESOLUTION;
static int s_natureActiveMaxX = -1;
static int s_natureActiveMinY = NATURE_INTERACTION_RESOLUTION;
static int s_natureActiveMaxY = -1;
static int s_natureWindMinX = NATURE_INTERACTION_RESOLUTION;
static int s_natureWindMaxX = -1;
static int s_natureWindMinY = NATURE_INTERACTION_RESOLUTION;
static int s_natureWindMaxY = -1;
static int s_natureAwakeMinX = NATURE_INTERACTION_RESOLUTION;
static int s_natureAwakeMaxX = -1;
static int s_natureAwakeMinY = NATURE_INTERACTION_RESOLUTION;
static int s_natureAwakeMaxY = -1;

// Cache độ cao mặt đất cho từng ô tương tác 64x64 để không phải sample lại mỗi frame
#define NATURE_GROUND_Y_INVALID (-1e20f)
static float s_natureCellGroundY[NATURE_INTERACTION_PIXEL_COUNT];
static float s_natureCellGroundYScratch[NATURE_INTERACTION_PIXEL_COUNT];

// Tip displacement of a rooted canopy element; independent of pixel recovery.
static Vector2 s_natureForceBend[NATURE_INTERACTION_PIXEL_COUNT];
static Vector2 s_natureForceVelocity[NATURE_INTERACTION_PIXEL_COUNT];
static Vector2 s_natureForceBendScratch[NATURE_INTERACTION_PIXEL_COUNT];
static Vector2 s_natureForceVelocityScratch[NATURE_INTERACTION_PIXEL_COUNT];
static const float kNatureCanopyMassKg = 0.003f;
static float s_natureForceDt = 0.0f;
static bool s_natureForceAwake = false;

static Vector2 s_natureInteractionCenter = {0};
static Vector2 s_natureRequestedFocusCenter = {0};
static bool s_natureInteractionReady = false;
static bool s_natureInteractionOpen = false;
static bool s_natureWindReceiverReady = false;
static WindMacroConfig s_natureWindMacro = {0};
static bool s_natureWindImpactEnabled = false;
static Vector2 s_natureWindImpactCenter = {0};
static Vector2 s_natureWindImpactDirection = {1.0f, 0.0f};
static int s_natureWindImpactType = 0;
static float s_natureWindImpactRadius = 0.0f;
static float s_natureWindImpactStrength = 0.0f;
static float s_natureWindImpactAge = 0.0f;
static int s_natureWindTraceDominantSlot = -1;
static float s_natureWindTraceNextTime = 0.0f;
static bool s_natureWindTraceVisibleUploaded = false;
static bool s_natureWindTraceShadowUploaded = false;
static MapNatureRenderStats s_natureRenderStats = {0};

// Bộ đếm frame phục vụ khử trùng lặp Uniform (Per-Frame Uniform Deduplication)
static unsigned int s_natureRenderFrameId = 1;
static unsigned int s_lastProjectedShadowFrameId = 0;
static unsigned int s_natureGrassStateVersion = 1;

// Chu kỳ lấy mẫu gió vĩ mô (20 Hz High / 15 Hz Med / 12 Hz Low)
#define NATURE_MACRO_RESOLUTION 32
static const float kNatureMacroWorldSize = 64.0f;
static const float kNatureMacroInterval = 1.0f / 10.0f;
static bool s_hadVisibleWaterThisFrame = false;
#define NATURE_MAX_VISIBLE_WATER_BOXES 8
static BoundingBox s_visibleWaterBoxes[NATURE_MAX_VISIBLE_WATER_BOXES];
static int s_visibleWaterBoxCount = 0;
static Vector2 s_natureMacroTimeRange = {0};
static WindMacroConfig s_natureMacroCachedConfig = {0};
static Texture2D s_natureMacroTexture = {0};
static Color s_natureMacroPixels[NATURE_MACRO_RESOLUTION * NATURE_MACRO_RESOLUTION];
static Vector4 s_natureMacroRegion = {0}; // centre x/z, size, reference height
static float s_natureMacroScale = 1.0f;
static bool s_natureMacroReady = false;
static bool s_natureMacroVerified = false;

// ============================================================================
// CACHED ENVIRONMENT FLAGS (Avoids per-frame/per-draw getenv() string scans)
// ============================================================================
typedef enum NatureShadowMode
{
    NATURE_SHADOW_HYBRID = 0,
    NATURE_SHADOW_REAL_ONLY,
    NATURE_SHADOW_PROJECTED_ONLY,
} NatureShadowMode;

static bool s_envFlagsInitialized = false;
static bool s_cachedWindTraceEnabled = false;
static NatureShadowMode s_cachedShadowMode = NATURE_SHADOW_HYBRID;
static bool s_cachedCasterFilterActive = false;
static bool s_cachedCasterAllowFlower = true;
static bool s_cachedCasterAllowMeadow = true;

static void Nature_InitEnvFlags(void)
{
    if (s_envFlagsInitialized)
        return;
    s_envFlagsInitialized = true;

    const char *trace = getenv("WUXING_WIND_RECEIVER_TRACE");
    s_cachedWindTraceEnabled = (trace != NULL && trace[0] != '\0' && trace[0] != '0');

    const char *mode = getenv("WUXING_NATURE_SHADOW_MODE");
    if (mode != NULL && (mode[0] == 'r' || mode[0] == 'R'))
        s_cachedShadowMode = NATURE_SHADOW_REAL_ONLY;
    else if (mode != NULL && (mode[0] == 'p' || mode[0] == 'P'))
        s_cachedShadowMode = NATURE_SHADOW_PROJECTED_ONLY;
    else
        s_cachedShadowMode = NATURE_SHADOW_HYBRID;

    const char *filter = getenv("WUXING_NATURE_SHADOW_CASTERS");
    if (filter == NULL || filter[0] == '\0' || filter[0] == 'a' || filter[0] == 'A')
    {
        s_cachedCasterFilterActive = false;
        s_cachedCasterAllowFlower = true;
        s_cachedCasterAllowMeadow = true;
    }
    else
    {
        s_cachedCasterFilterActive = true;
        if (filter[0] == 'f' || filter[0] == 'F')
        {
            s_cachedCasterAllowFlower = true;
            s_cachedCasterAllowMeadow = false;
        }
        else if (filter[0] == 'm' || filter[0] == 'M' || filter[0] == 'g' || filter[0] == 'G')
        {
            s_cachedCasterAllowFlower = false;
            s_cachedCasterAllowMeadow = true;
        }
        else if (filter[0] == 'n' || filter[0] == 'N')
        {
            s_cachedCasterAllowFlower = false;
            s_cachedCasterAllowMeadow = false;
        }
        else
        {
            s_cachedCasterAllowFlower = true;
            s_cachedCasterAllowMeadow = true;
        }
    }
}

static inline bool Nature_WindTraceEnabled(void)
{
    if (!s_envFlagsInitialized)
        Nature_InitEnvFlags();
    return s_cachedWindTraceEnabled;
}

static inline NatureShadowMode Nature_GetShadowMode(void)
{
    if (!s_envFlagsInitialized)
        Nature_InitEnvFlags();
    return s_cachedShadowMode;
}

static inline bool Nature_ShadowCasterTypeEnabled(bool flower)
{
    if (!s_envFlagsInitialized)
        Nature_InitEnvFlags();
    return flower ? s_cachedCasterAllowFlower : s_cachedCasterAllowMeadow;
}

static inline bool Nature_ShadowCasterFilterActive(void)
{
    if (!s_envFlagsInitialized)
        Nature_InitEnvFlags();
    return s_cachedCasterFilterActive;
}

// ============================================================================
// PER-SHADER UNIFORM LOCATION & FRAME STATE CACHE
// (Eliminates runtime glGetUniformLocation & redundant per-chunk Vulkan uploads)
// ============================================================================
#define NATURE_MAX_CACHED_SHADERS 24

typedef struct
{
    unsigned int shaderId;
    uintptr_t locsKey;
    int worldFromShaderSpace;
    int worldOffset;
    int time;
    int windStrength;
    int lightDir;
    int lightColor;
    int ambientColor;
    int groundBounceTint;
    int aerialHaze;
    int viewPos;
    int sssParams;
    int useTexture;
    int alphaCutoff;
    int alphaCoverage;
    int grassTipSoftening;
    int interactionEnabled;
    int interactionCenter;
    int interactionWorldSize;
    int interactionMaxBend;
    int interactionMap;
    int windImpactEnabled;
    int windImpactCenter;
    int windImpactDirection;
    int windImpactType;
    int windImpactRadius;
    int windImpactStrength;
    int windImpactAge;
    int shadowMap;
    int staticShadowMap;
    int cloudNoise;
    int windCacheEnabled;
    int windCacheRegion;
    int windCacheScale;
    int windCacheTimeRange;
    int windCacheMap;
    int windBaseVelocity;
    int windGustAmplitude;
    int windNoiseScale;
    int windNoiseSpeed;
    int windFieldDetail;
    int natureWindResponse;
    int grassStateParams;
    int grassBurnZoneCount;
    int grassZoneKindMask;
    int grassBurnZones;
    int lightTravel;
    int shadowTint;
    int projectionScale;
    int widthScale;
    int tipWidth;
    int shadowStrength;
    int seismicOriginDir;
    int seismicParams;
    int seismicProfile;
    int gfxDebugView;
    int gfxDebugFlags;

    // Trạng thái đã upload gần nhất trên shader này để tránh gọi lại SetShaderValue dư thừa
    unsigned int lastVisibleFrameId;
    unsigned int lastShadowFrameId;
    unsigned int lastGrassStateVersion;
    int lastUseTexture;
    int lastResponseKind;
    int lastWindCacheEnabled;
    float lastAlphaCutoff;
    float lastWindStrength;
    float lastTime;
    Vector3 lastViewPos;
    Vector2 lastFallbackDirection;
    bool lastWorldWasIdentity;
    bool staticConstantsUploaded;
} NatureShaderLocs;

static NatureShaderLocs s_natureShaderLocCache[NATURE_MAX_CACHED_SHADERS];
static int s_natureShaderLocCacheCount = 0;

static void Nature_InvalidateShaderStateCache(void)
{
    for (int i = 0; i < s_natureShaderLocCacheCount; i++)
    {
        s_natureShaderLocCache[i].lastVisibleFrameId = 0;
        s_natureShaderLocCache[i].lastShadowFrameId = 0;
        s_natureShaderLocCache[i].lastWindCacheEnabled = -1;
        s_natureShaderLocCache[i].lastGrassStateVersion = 0;
        s_natureShaderLocCache[i].staticConstantsUploaded = false;
    }
}

static NatureShaderLocs *Nature_GetCachedLocsMutable(Shader shader)
{
    static unsigned int victim = 0;
    int slot = -1;
    for (int i = 0; i < s_natureShaderLocCacheCount; i++)
    {
        if (s_natureShaderLocCache[i].shaderId != shader.id) continue;
        if (s_natureShaderLocCache[i].locsKey == (uintptr_t)shader.locs)
            return &s_natureShaderLocCache[i];
        slot = i;
        break;
    }
    if (slot < 0)
        slot = s_natureShaderLocCacheCount < NATURE_MAX_CACHED_SHADERS
             ? s_natureShaderLocCacheCount++ : (int)(victim++ % NATURE_MAX_CACHED_SHADERS);
    NatureShaderLocs *locs = &s_natureShaderLocCache[slot];
    memset(locs, 0, sizeof(*locs));
    locs->shaderId = shader.id;
    locs->locsKey = (uintptr_t)shader.locs;
    locs->worldFromShaderSpace = GetShaderLocation(shader, "u_worldFromShaderSpace");
    locs->worldOffset = GetShaderLocation(shader, "u_worldOffset");
    locs->time = GetShaderLocation(shader, "u_time");
    locs->windStrength = GetShaderLocation(shader, "u_windStrength");
    locs->lightDir = GetShaderLocation(shader, "u_lightDir");
    locs->lightColor = GetShaderLocation(shader, "u_lightColor");
    locs->ambientColor = GetShaderLocation(shader, "u_ambientColor");
    locs->groundBounceTint = GetShaderLocation(shader, "u_groundBounceTint");
    locs->aerialHaze = GetShaderLocation(shader, "u_aerialHaze");
    locs->viewPos = GetShaderLocation(shader, "u_viewPos");
    locs->sssParams = GetShaderLocation(shader, "u_sssParams");
    locs->useTexture = GetShaderLocation(shader, "u_useTexture");
    locs->alphaCutoff = GetShaderLocation(shader, "u_alphaCutoff");
    locs->gfxDebugView = GetShaderLocation(shader, "u_gfxDebugView");
    locs->gfxDebugFlags = GetShaderLocation(shader, "u_gfxDebugFlags");
    locs->alphaCoverage = GetShaderLocation(shader, "u_alphaCoverage");
    locs->grassTipSoftening = GetShaderLocation(shader, "u_grassTipSoftening");
    locs->interactionEnabled = GetShaderLocation(shader, "u_interactionEnabled");
    locs->interactionCenter = GetShaderLocation(shader, "u_interactionCenter");
    locs->interactionWorldSize = GetShaderLocation(shader, "u_interactionWorldSize");
    locs->interactionMaxBend = GetShaderLocation(shader, "u_interactionMaxBend");
    locs->interactionMap = GetShaderLocation(shader, "u_interactionMap");
    locs->windImpactEnabled = GetShaderLocation(shader, "u_windImpactEnabled");
    locs->windImpactCenter = GetShaderLocation(shader, "u_windImpactCenter");
    locs->windImpactDirection = GetShaderLocation(shader, "u_windImpactDirection");
    locs->windImpactType = GetShaderLocation(shader, "u_windImpactType");
    locs->windImpactRadius = GetShaderLocation(shader, "u_windImpactRadius");
    locs->windImpactStrength = GetShaderLocation(shader, "u_windImpactStrength");
    locs->windImpactAge = GetShaderLocation(shader, "u_windImpactAge");
    locs->shadowMap = GetShaderLocation(shader, "shadowMap");
    locs->staticShadowMap = GetShaderLocation(shader, "staticShadowMap");
    locs->cloudNoise = GetShaderLocation(shader, "u_cloudNoise");
    locs->windCacheEnabled = GetShaderLocation(shader, "u_windCacheEnabled");
    locs->windCacheRegion = GetShaderLocation(shader, "u_windCacheRegion");
    locs->windCacheScale = GetShaderLocation(shader, "u_windCacheScale");
    locs->windCacheTimeRange = GetShaderLocation(shader, "u_windCacheTimeRange");
    locs->windCacheMap = GetShaderLocation(shader, "u_windCacheMap");
    locs->windBaseVelocity = GetShaderLocation(shader, "u_windBaseVelocity");
    locs->windGustAmplitude = GetShaderLocation(shader, "u_windGustAmplitude");
    locs->windNoiseScale = GetShaderLocation(shader, "u_windNoiseScale");
    locs->windNoiseSpeed = GetShaderLocation(shader, "u_windNoiseSpeed");
    locs->windFieldDetail = GetShaderLocation(shader, "u_windFieldDetail");
    locs->natureWindResponse = GetShaderLocation(shader, "u_natureWindResponse");
    locs->grassStateParams = GetShaderLocation(shader, "u_grassStateParams");
    locs->grassBurnZoneCount = GetShaderLocation(shader, "u_grassBurnZoneCount");
    locs->grassZoneKindMask = GetShaderLocation(shader, "u_grassZoneKindMask");
    locs->grassBurnZones = GetShaderLocation(shader, "u_grassBurnZones");
    locs->lightTravel = GetShaderLocation(shader, "u_lightTravel");
    locs->shadowTint = GetShaderLocation(shader, "u_shadowTint");
    locs->projectionScale = GetShaderLocation(shader, "u_projectionScale");
    locs->widthScale = GetShaderLocation(shader, "u_widthScale");
    locs->tipWidth = GetShaderLocation(shader, "u_tipWidth");
    locs->shadowStrength = GetShaderLocation(shader, "u_shadowStrength");
    locs->seismicOriginDir = GetShaderLocation(shader, "u_seismicOriginDir");
    locs->seismicParams = GetShaderLocation(shader, "u_seismicParams");
    locs->seismicProfile = GetShaderLocation(shader, "u_seismicProfile");

    locs->lastUseTexture = -1;
    locs->lastResponseKind = -1;
    locs->lastWindCacheEnabled = -1;
    locs->lastAlphaCutoff = -1.0f;
    locs->lastWindStrength = -1.0f;
    locs->lastWorldWasIdentity = false;
    locs->staticConstantsUploaded = false;

    // Note: Do NOT call BeginShaderMode/EndShaderMode here! Callers invoke
    // Nature_UpdateShader inside an already-active BeginShaderMode scope;
    // static constants are uploaded safely on first active draw.
    return locs;
}

static inline const NatureShaderLocs *Nature_GetCachedLocs(Shader shader)
{
    return Nature_GetCachedLocsMutable(shader);
}

static inline unsigned char Nature_EncodeMacroComponentFast(float value, float invScale)
{
    float normalized = value * invScale;
    normalized = (normalized > -1.0f) ? ((normalized < 1.0f) ? normalized : 1.0f) : -1.0f;
    return (unsigned char)((normalized * 0.5f + 0.5f) * 255.0f + 0.5f);
}

static Vector2 Nature_DecodeMacroAtCell(int x, int z, float fraction)
{
    if (x < 0)
        x = 0;
    else if (x >= NATURE_MACRO_RESOLUTION)
        x = NATURE_MACRO_RESOLUTION - 1;
    if (z < 0)
        z = 0;
    else if (z >= NATURE_MACRO_RESOLUTION)
        z = NATURE_MACRO_RESOLUTION - 1;
    const Color pixel = s_natureMacroPixels[z * NATURE_MACRO_RESOLUTION + x];
    return (Vector2){
        (((float)pixel.r + ((float)pixel.b - (float)pixel.r) * fraction) * (2.0f / 255.0f) - 1.0f) * s_natureMacroScale,
        (((float)pixel.g + ((float)pixel.a - (float)pixel.g) * fraction) * (2.0f / 255.0f) - 1.0f) * s_natureMacroScale,
    };
}

static void Nature_VerifyMacroCache(void)
{
    if (s_natureMacroVerified || !Nature_WindTraceEnabled())
        return;
    s_natureMacroVerified = true;
    const float cellSize = kNatureMacroWorldSize / NATURE_MACRO_RESOLUTION;
    float sumErrorSq = 0.0f;
    float maxError = 0.0f;
    const float stepGrid = (float)(NATURE_MACRO_RESOLUTION - 4) / 3.0f;
    for (int z = 0; z < 4; z++)
    {
        for (int x = 0; x < 4; x++)
        {
            const float gridX = 1.37f + (float)x * stepGrid;
            const float gridZ = 1.61f + (float)z * stepGrid;
            const int ix = (int)gridX;
            const int iz = (int)gridZ;
            const Vector2 lower = Vector2Lerp(Nature_DecodeMacroAtCell(ix, iz, 0.5f),
                                              Nature_DecodeMacroAtCell(ix + 1, iz, 0.5f), gridX - (float)ix);
            const Vector2 upper = Vector2Lerp(Nature_DecodeMacroAtCell(ix, iz + 1, 0.5f),
                                              Nature_DecodeMacroAtCell(ix + 1, iz + 1, 0.5f), gridX - (float)ix);
            const Vector2 cached = Vector2Lerp(lower, upper, gridZ - (float)iz);
            const Vector3 position = {
                s_natureMacroRegion.x - kNatureMacroWorldSize * 0.5f + (gridX + 0.5f) * cellSize,
                s_natureMacroRegion.w + 0.35f,
                s_natureMacroRegion.y - kNatureMacroWorldSize * 0.5f + (gridZ + 0.5f) * cellSize,
            };
            const Vector3 exact = Wind_GetMacroAt(position, s_natureMacroTimeRange.x + s_natureMacroTimeRange.y * 0.5f);
            const float dx = cached.x - exact.x;
            const float dz = cached.y - exact.z;
            const float errorSq = dx * dx + dz * dz;
            sumErrorSq += errorSq;
            maxError = fmaxf(maxError, sqrtf(errorSq));
        }
    }
    TraceLog(LOG_INFO, "NATURE_MACRO_CACHE_PARITY: samples=16 rms_error_mps=%.4f max_error_mps=%.4f",
             sqrtf(sumErrorSq / 16.0f), maxError);
}

static void Nature_UpdateMacroCache(float time)
{
    if (!isfinite(time) || !isfinite(s_natureWindMacro.gustAmplitude) ||
        !isfinite(s_natureWindMacro.noiseScale) || !isfinite(s_natureWindMacro.noiseSpeed) ||
        !isfinite(s_natureWindMacro.baseDirection.x) || !isfinite(s_natureWindMacro.baseDirection.y) ||
        !isfinite(s_natureWindMacro.baseDirection.z) ||
        s_natureWindMacro.gustAmplitude <= 0.0001f ||
        Vector3LengthSqr(s_natureWindMacro.baseDirection) < 0.00000001f ||
        s_natureWindMacro.noiseScale > 0.15f ||
        !isfinite(camera.target.x) || !isfinite(camera.target.y) || !isfinite(camera.target.z))
    {
        s_natureMacroReady = false;
        return;
    }

    const GfxQuality q = GfxQuality_Get();
    const float interval = (q >= GFX_HIGH) ? kNatureMacroInterval
                                           : (q == GFX_MED ? (1.0f / 15.0f) : (1.0f / 12.0f));

    const float cellSize = kNatureMacroWorldSize / NATURE_MACRO_RESOLUTION;
    const float invCellSize = (float)NATURE_MACRO_RESOLUTION / kNatureMacroWorldSize;
    const Vector4 region = {
        roundf(camera.target.x * invCellSize) * cellSize,
        roundf(camera.target.z * invCellSize) * cellSize,
        kNatureMacroWorldSize,
        camera.target.y,
    };
    float sampleTime = fmaxf(0.0f, time - 0.035f);
    const bool sameMacro = s_natureWindMacro.baseDirection.x == s_natureMacroCachedConfig.baseDirection.x &&
                           s_natureWindMacro.baseDirection.y == s_natureMacroCachedConfig.baseDirection.y &&
                           s_natureWindMacro.baseDirection.z == s_natureMacroCachedConfig.baseDirection.z &&
                           s_natureWindMacro.gustAmplitude == s_natureMacroCachedConfig.gustAmplitude &&
                           s_natureWindMacro.noiseScale == s_natureMacroCachedConfig.noiseScale &&
                           s_natureWindMacro.noiseSpeed == s_natureMacroCachedConfig.noiseSpeed &&
                           s_natureWindMacro.terrainLiftK == s_natureMacroCachedConfig.terrainLiftK;
    const bool compatibleCache = s_natureMacroReady && sameMacro &&
                                 fabsf(region.w - s_natureMacroRegion.w) < 0.25f &&
                                 interval == s_natureMacroTimeRange.y;
    const bool sameRegion = compatibleCache &&
                            region.x == s_natureMacroRegion.x && region.y == s_natureMacroRegion.y;

    if (sameRegion &&
        sampleTime >= s_natureMacroTimeRange.x &&
        sampleTime <= s_natureMacroTimeRange.x + s_natureMacroTimeRange.y)
        return;

    // Spatial scroll within the existing two temporal slices. Retain exact
    // world-space samples and evaluate only newly exposed rows/columns.
    if (compatibleCache && !sameRegion &&
        sampleTime >= s_natureMacroTimeRange.x &&
        sampleTime <= s_natureMacroTimeRange.x + s_natureMacroTimeRange.y)
    {
        const int n = NATURE_MACRO_RESOLUTION;
        const double sx = ((double)region.x - s_natureMacroRegion.x) / cellSize;
        const double sz = ((double)region.y - s_natureMacroRegion.y) / cellSize;
        if (isfinite(sx) && isfinite(sz) && fabs(sx) < n && fabs(sz) < n &&
            sx == round(sx) && sz == round(sz))
        {
            const int dx = (int)sx, dz = (int)sz;
            Color shifted[NATURE_MACRO_RESOLUTION * NATURE_MACRO_RESOLUTION];
            const float startX = region.x - kNatureMacroWorldSize * 0.5f + 0.5f * cellSize;
            const float startZ = region.y - kNatureMacroWorldSize * 0.5f + 0.5f * cellSize;
            const float t0 = s_natureMacroTimeRange.x;
            const float t1 = t0 + s_natureMacroTimeRange.y;
            const float invScale = 1.0f / s_natureMacroScale;
            for (int z = 0; z < n; ++z)
            {
                const int oldZ = z + dz;
                for (int x = 0; x < n; ++x)
                {
                    const int oldX = x + dx;
                    if ((unsigned)oldX < (unsigned)n && (unsigned)oldZ < (unsigned)n)
                    {
                        shifted[z*n+x] = s_natureMacroPixels[oldZ*n+oldX];
                        continue;
                    }
                    const Vector3 pos = {startX + x * cellSize, s_natureMacroRegion.w,
                                         startZ + z * cellSize};
                    const Vector3 a = Wind_GetMacroAt(pos, t0);
                    const Vector3 b = Wind_GetMacroAt(pos, t1);
                    shifted[z*n+x] = (Color){Nature_EncodeMacroComponentFast(a.x, invScale),
                                             Nature_EncodeMacroComponentFast(a.z, invScale),
                                             Nature_EncodeMacroComponentFast(b.x, invScale),
                                             Nature_EncodeMacroComponentFast(b.z, invScale)};
                }
            }
            memcpy(s_natureMacroPixels, shifted, sizeof(shifted));
            s_natureMacroRegion.x = region.x;
            s_natureMacroRegion.y = region.y;
            UpdateTexture(s_natureMacroTexture, s_natureMacroPixels);
            return;
        }
    }

    const bool canShiftSlice = sameRegion &&
                               (sampleTime >= s_natureMacroTimeRange.x + s_natureMacroTimeRange.y) &&
                               (sampleTime < s_natureMacroTimeRange.x + s_natureMacroTimeRange.y + interval * 1.5f);

    if (canShiftSlice)
        sampleTime = s_natureMacroTimeRange.x + s_natureMacroTimeRange.y;

    // The reused slice must retain the same sampling height as its successor.
    const float referenceY = canShiftSlice ? s_natureMacroRegion.w : region.w;
    s_natureMacroRegion = region;
    s_natureMacroRegion.w = referenceY;
    s_natureMacroTimeRange = (Vector2){sampleTime, interval};
    s_natureMacroCachedConfig = s_natureWindMacro;
    const float baseSpeed = Vector3Length(s_natureWindMacro.baseDirection);
    const float gust = fmaxf(s_natureWindMacro.gustAmplitude, 0.0f);
    const float maxBase = fmaxf(fabsf(s_natureWindMacro.baseDirection.x),
                                fabsf(s_natureWindMacro.baseDirection.z));
    s_natureMacroScale = fmaxf(1.0f, maxBase * (1.0f + gust) + gust * fmaxf(baseSpeed, 2.0f));
    if (!isfinite(s_natureMacroScale) || !isfinite(region.x) || !isfinite(region.y))
    {
        s_natureMacroReady = false;
        return;
    }
    const float invMacroScale = 1.0f / s_natureMacroScale;

    const float futureTime = sampleTime + interval;
    const float startX = s_natureMacroRegion.x - kNatureMacroWorldSize * 0.5f + 0.5f * cellSize;
    const float startZ = s_natureMacroRegion.y - kNatureMacroWorldSize * 0.5f + 0.5f * cellSize;

    for (int z = 0; z < NATURE_MACRO_RESOLUTION; z++)
    {
        const float posZ = startZ + (float)z * cellSize;
        const int rowOffset = z * NATURE_MACRO_RESOLUTION;
        for (int x = 0; x < NATURE_MACRO_RESOLUTION; x++)
        {
            const int idx = rowOffset + x;
            const Vector3 position = {
                startX + (float)x * cellSize,
                s_natureMacroRegion.w,
                posZ,
            };
            const Vector3 future = Wind_GetMacroAt(position, futureTime);
            if (canShiftSlice)
            {
                const Color prev = s_natureMacroPixels[idx];
                s_natureMacroPixels[idx] = (Color){
                    prev.b,
                    prev.a,
                    Nature_EncodeMacroComponentFast(future.x, invMacroScale),
                    Nature_EncodeMacroComponentFast(future.z, invMacroScale),
                };
            }
            else
            {
                const Vector3 grass = Wind_GetMacroAt(position, sampleTime);
                s_natureMacroPixels[idx] = (Color){
                    Nature_EncodeMacroComponentFast(grass.x, invMacroScale),
                    Nature_EncodeMacroComponentFast(grass.z, invMacroScale),
                    Nature_EncodeMacroComponentFast(future.x, invMacroScale),
                    Nature_EncodeMacroComponentFast(future.z, invMacroScale),
                };
            }
        }
    }
    if (s_natureMacroTexture.id == 0)
    {
        Image image = {
            .data = s_natureMacroPixels,
            .width = NATURE_MACRO_RESOLUTION,
            .height = NATURE_MACRO_RESOLUTION,
            .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
        };
        s_natureMacroTexture = LoadTextureFromImage(image);
        if (s_natureMacroTexture.id != 0)
        {
            SetTextureFilter(s_natureMacroTexture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(s_natureMacroTexture, TEXTURE_WRAP_CLAMP);
        }
    }
    else
    {
        UpdateTexture(s_natureMacroTexture, s_natureMacroPixels);
    }
    s_natureMacroReady = (s_natureMacroTexture.id != 0);
    if (s_natureMacroReady && Nature_WindTraceEnabled())
        Nature_VerifyMacroCache();
}

static void Nature_BeginWindReceiverShader(Shader shader)
{
    BeginShaderMode(shader); // WIND_RECEIVER_UNIFORM_SCOPE
}

// Raw instanced draws bypass DrawMesh's material bindings. Reserve 0 for
// instances, 6 for the atlas and 7 for bark/waves, as in the meadow path.
static bool s_natureInstancePass;
static unsigned int s_natureInstanceMask;

static void Nature_BeginInstanceReceiver(Shader shader)
{
    Nature_BeginWindReceiverShader(shader);
    s_natureInstancePass = true;
}

static void Nature_BindInstanceTexture(Shader shader, int loc, int unit, unsigned int id)
{
    if (loc < 0) return;
    rlActiveTextureSlot(unit);
    rlEnableTexture(id ? id : rlGetTextureIdDefault());
    SetShaderValue(shader, loc, &unit, SHADER_UNIFORM_INT);
    s_natureInstanceMask |= 1u << unit;
}

static void Nature_BindInstanceReceivers(Shader shader, const NatureShaderLocs *locs, bool caster)
{
    if (!s_natureInstancePass || s_natureInstanceMask) return;
    Nature_BindInstanceTexture(shader, locs->windCacheMap, 1, s_natureMacroTexture.id);
    Nature_BindInstanceTexture(shader, locs->interactionMap, 2, s_natureInteractionTexture.id);
    if (!caster)
    {
        // Velocity shaders use unit 3 for previous interaction and have no cloud sampler.
        if (locs->cloudNoise >= 0)
            Nature_BindInstanceTexture(shader, locs->cloudNoise, 3, Environment_GetCloudShadowFrame().noiseTexture.id);
        if (locs->shadowMap >= 0)
            Nature_BindInstanceTexture(shader, locs->shadowMap, 4, EnvShadow_GetShadowMap().id);
        if (locs->staticShadowMap >= 0)
            Nature_BindInstanceTexture(shader, locs->staticShadowMap, 5, EnvShadow_GetStaticShadowMap().id);
    }
    rlActiveTextureSlot(0);
}

static void Nature_EndWindReceiverShader(void)
{
    if (s_natureInstancePass)
    {
        for (int i = 1; i <= 5; ++i)
        {
            if (!(s_natureInstanceMask & (1u << i))) continue;
            rlActiveTextureSlot(i);
            rlDisableTexture();
        }
        rlActiveTextureSlot(0);
        s_natureInstanceMask = 0;
        s_natureInstancePass = false;
    }
    EndShaderMode(); // WIND_RECEIVER_UNIFORM_SCOPE
}

void MapProp_ResetNatureRenderStats(void)
{
    s_natureRenderStats = (MapNatureRenderStats){0};
    s_hadVisibleWaterThisFrame = false;
    s_visibleWaterBoxCount = 0;
    s_natureRenderFrameId++;
    if (s_natureRenderFrameId == 0)
        s_natureRenderFrameId = 1;
}

bool MapProp_HadVisibleWaterThisFrame(void)
{
    return s_hadVisibleWaterThisFrame;
}

int MapProp_GetVisibleWaterBoxes(BoundingBox *outBoxes, int maxBoxes)
{
    if (!outBoxes || maxBoxes <= 0 || s_visibleWaterBoxCount <= 0)
        return 0;
    const int n = s_visibleWaterBoxCount < maxBoxes ? s_visibleWaterBoxCount : maxBoxes;
    for (int i = 0; i < n; ++i)
        outBoxes[i] = s_visibleWaterBoxes[i];
    return n;
}

MapNatureRenderStats MapProp_GetNatureRenderStats(void)
{
    return s_natureRenderStats;
}

static inline Color Nature_EmptyInteractionPixel(void)
{
    return (Color){128, 128, 0, 255};
}

static inline Vector2 Nature_DecodeInteractionPixel(Color pixel)
{
    if (pixel.b == 0)
        return (Vector2){0.0f, 0.0f};
    const float bend = (float)pixel.b * (kNatureInteractionMaxBend / 255.0f);
    return (Vector2){
        ((float)pixel.r * (2.0f / 255.0f) - 1.0f) * bend,
        ((float)pixel.g * (2.0f / 255.0f) - 1.0f) * bend,
    };
}

static inline Color Nature_EncodeInteractionPixel(Vector2 bend)
{
    const float magSq = bend.x * bend.x + bend.y * bend.y;
    if (!isfinite(magSq) || magSq <= 0.00000001f)
        return Nature_EmptyInteractionPixel();
    float magnitude = sqrtf(magSq);
    if (magnitude > kNatureInteractionMaxBend)
    {
        const float scale = kNatureInteractionMaxBend / magnitude;
        bend.x *= scale;
        bend.y *= scale;
        magnitude = kNatureInteractionMaxBend;
    }
    const float inverseMagnitude = 1.0f / magnitude;
    const float directionX = fmaxf(-1.0f, fminf(1.0f, bend.x * inverseMagnitude));
    const float directionZ = fmaxf(-1.0f, fminf(1.0f, bend.y * inverseMagnitude));
    return (Color){
        (unsigned char)((directionX * 0.5f + 0.5f) * 255.0f + 0.5f),
        (unsigned char)((directionZ * 0.5f + 0.5f) * 255.0f + 0.5f),
        (unsigned char)(magnitude * (255.0f / kNatureInteractionMaxBend) + 0.5f),
        255,
    };
}

static inline float Nature_GetCachedCellGroundY(int index, float worldX, float worldZ)
{
    const float cached = s_natureCellGroundY[index];
    if (cached > NATURE_GROUND_Y_INVALID * 0.1f)
        return cached;
    // Cache the static terrain, not a transient seismic displacement.
    float y;
    if (!MapManager_SampleBaseHeight(worldX, worldZ, NULL, &y) || !isfinite(y))
        return NAN;
    s_natureCellGroundY[index] = y;
    return y;
}

static void Nature_InitInteraction(void)
{
    if (s_natureInteractionReady)
        return;
    s_natureInteractionUploadValid = false;
    s_natureInteractionDirty = false;
    s_natureInteractionScrolled = false;
    s_natureInteractionHasData = false;
    s_natureWindAccumDirty = false;
    s_natureLastUploadHadWind = false;
    s_natureInteractorAddedThisFrame = false;
    s_natureInteractionUploadTimer = 0.0f;
    s_natureActiveMinX = NATURE_INTERACTION_RESOLUTION;
    s_natureActiveMaxX = -1;
    s_natureActiveMinY = NATURE_INTERACTION_RESOLUTION;
    s_natureActiveMaxY = -1;
    s_natureWindMinX = NATURE_INTERACTION_RESOLUTION;
    s_natureWindMaxX = -1;
    s_natureWindMinY = NATURE_INTERACTION_RESOLUTION;
    s_natureWindMaxY = -1;
    s_natureAwakeMinX = NATURE_INTERACTION_RESOLUTION;
    s_natureAwakeMaxX = -1;
    s_natureAwakeMinY = NATURE_INTERACTION_RESOLUTION;
    s_natureAwakeMaxY = -1;

    const Color empty = Nature_EmptyInteractionPixel();
    for (int i = 0; i < NATURE_INTERACTION_PIXEL_COUNT; i++)
    {
        s_natureInteractionPixels[i] = empty;
        s_natureInteractionScratch[i] = empty;
        s_natureInteractionBend[i] = 0.0f;
        s_natureInteractionBendScratch[i] = 0.0f;
        s_natureWindAccum[i] = (Vector2){0.0f, 0.0f};
        s_natureCellGroundY[i] = NATURE_GROUND_Y_INVALID;
    }
    // The CPU pixels already exist; avoid a second allocation and fill.
    Image image = {.data = s_natureInteractionPixels,
                   .width = NATURE_INTERACTION_RESOLUTION,
                   .height = NATURE_INTERACTION_RESOLUTION, .mipmaps = 1,
                   .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    s_natureInteractionTexture = LoadTextureFromImage(image);
    s_natureInteractionReady = (s_natureInteractionTexture.id != 0);
    if (s_natureInteractionReady)
    {
        SetTextureFilter(s_natureInteractionTexture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_natureInteractionTexture, TEXTURE_WRAP_CLAMP);
    }
    if (!s_natureInteractionReady) return;
    s_naturePrevInteractionTexture = LoadTextureFromImage(image);
    s_naturePrevInteractionReady = (s_naturePrevInteractionTexture.id != 0);
    s_natureInteractionSwapped = false;
    s_hasLastInteractorXZ = false;
    s_naturePrevInteractionCenter = s_natureInteractionCenter;
    if (s_naturePrevInteractionReady)
    {
        SetTextureFilter(s_naturePrevInteractionTexture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_naturePrevInteractionTexture, TEXTURE_WRAP_CLAMP);
    }
}

// Fast row-wise 2D grid scroll for float arrays (fills uncovered margins with fillVal)
static void Nature_ScrollFloatGrid(float *restrict grid, float *restrict scratch,
                                   int shiftX, int shiftY, float fillVal)
{
    const int N = NATURE_INTERACTION_RESOLUTION;
    const int xStart = (shiftX < 0) ? -shiftX : 0;
    const int xEnd = (shiftX > 0) ? (N - shiftX) : N;
    const int copyCount = (xEnd > xStart) ? (xEnd - xStart) : 0;

    for (int y = 0; y < N; y++)
    {
        const int srcY = y + shiftY;
        float *dstRow = scratch + y * N;
        if (srcY >= 0 && srcY < N && copyCount > 0)
        {
            for (int x = 0; x < xStart; x++)
                dstRow[x] = fillVal;
            memcpy(dstRow + xStart, grid + srcY * N + xStart + shiftX, (size_t)copyCount * sizeof(float));
            for (int x = xEnd; x < N; x++)
                dstRow[x] = fillVal;
        }
        else
        {
            for (int x = 0; x < N; x++)
                dstRow[x] = fillVal;
        }
    }
    memcpy(grid, scratch, (size_t)(N * N) * sizeof(float));
}

// Fast row-wise 2D grid scroll for Vector2 arrays (zero-fills uncovered margins)
static void Nature_ScrollVec2Grid(Vector2 *restrict grid, Vector2 *restrict scratch,
                                  int shiftX, int shiftY)
{
    const int N = NATURE_INTERACTION_RESOLUTION;
    const int xStart = (shiftX < 0) ? -shiftX : 0;
    const int xEnd = (shiftX > 0) ? (N - shiftX) : N;
    const int copyCount = (xEnd > xStart) ? (xEnd - xStart) : 0;

    for (int y = 0; y < N; y++)
    {
        const int srcY = y + shiftY;
        Vector2 *dstRow = scratch + y * N;
        if (srcY >= 0 && srcY < N && copyCount > 0)
        {
            if (xStart > 0)
                memset(dstRow, 0, (size_t)xStart * sizeof(Vector2));
            memcpy(dstRow + xStart, grid + srcY * N + xStart + shiftX, (size_t)copyCount * sizeof(Vector2));
            if (xEnd < N)
                memset(dstRow + xEnd, 0, (size_t)(N - xEnd) * sizeof(Vector2));
        }
        else
        {
            memset(dstRow, 0, (size_t)N * sizeof(Vector2));
        }
    }
    memcpy(grid, scratch, (size_t)(N * N) * sizeof(Vector2));
}

// Clip before converting to int: large world positions, radii and teleports
// must never cause undefined float-to-int conversions or huge loops.
static bool Nature_ClipGridRect(double minX, double maxX, double minZ, double maxZ,
                                double originX, double originZ, double invCell,
                                int *x0, int *x1, int *z0, int *z1)
{
    const int n = NATURE_INTERACTION_RESOLUTION;
    double a = floor((minX - originX) * invCell);
    double b = ceil((maxX - originX) * invCell);
    double c = floor((minZ - originZ) * invCell);
    double d = ceil((maxZ - originZ) * invCell);
    if (!isfinite(a) || !isfinite(b) || !isfinite(c) || !isfinite(d) ||
        minX > maxX || minZ > maxZ || b < 0 || a >= n || d < 0 || c >= n)
        return false;
    *x0 = (int)fmax(0, a); *x1 = (int)fmin(n - 1, b);
    *z0 = (int)fmax(0, c); *z1 = (int)fmin(n - 1, d);
    return *x0 <= *x1 && *z0 <= *z1;
}

static int Nature_SafeGridShift(float next, float previous, float invCell)
{
    const double shift = ((double)next - previous) * invCell;
    const int n = NATURE_INTERACTION_RESOLUTION;
    if (!isfinite(shift) || shift >= n) return n;
    if (shift <= -n) return -n;
    return (int)round(shift);
}

static void Nature_ScrollAndDecayInteraction(Vector2 newCenter, float dt)
{
    const int N = NATURE_INTERACTION_RESOLUTION;
    const float invCellSize = (float)N / kNatureInteractionWorldSize;
    if (!isfinite(newCenter.x) || !isfinite(newCenter.y)) return;
    const int shiftX = Nature_SafeGridShift(newCenter.x, s_natureInteractionCenter.x, invCellSize);
    const int shiftY = Nature_SafeGridShift(newCenter.y, s_natureInteractionCenter.y, invCellSize);
    const float decay = (dt > 0.0f) ? expf(-dt * 1.45f) : 1.0f; // Smooth ~0.8s grass rebound after parting
    const float kClearThreshold = 1.5f / 255.0f;
    const Color empty = Nature_EmptyInteractionPixel();

    if (shiftX == 0 && shiftY == 0)
    {
        if (dt > 0.0f && s_natureInteractionHasData && s_natureActiveMinX <= s_natureActiveMaxX)
        {
            int nextMinX = N, nextMaxX = -1;
            int nextMinY = N, nextMaxY = -1;
            for (int y = s_natureActiveMinY; y <= s_natureActiveMaxY; y++)
            {
                const int row = y * N;
                for (int x = s_natureActiveMinX; x <= s_natureActiveMaxX; x++)
                {
                    const int i = row + x;
                    float bf = s_natureInteractionBend[i];
                    if (bf > 0.0f)
                    {
                        bf *= decay;
                        if (bf < kClearThreshold)
                        {
                            s_natureInteractionBend[i] = 0.0f;
                            s_natureInteractionPixels[i] = empty;
                            s_natureInteractionDirty = true;
                        }
                        else
                        {
                            s_natureInteractionBend[i] = bf;
                            const unsigned char nextB = (unsigned char)(bf * 255.0f + 0.5f);
                            if (nextB != s_natureInteractionPixels[i].b)
                            {
                                s_natureInteractionPixels[i].b = nextB;
                                s_natureInteractionDirty = true;
                            }
                            if (x < nextMinX)
                                nextMinX = x;
                            if (x > nextMaxX)
                                nextMaxX = x;
                            if (y < nextMinY)
                                nextMinY = y;
                            if (y > nextMaxY)
                                nextMaxY = y;
                        }
                    }
                }
            }
            s_natureActiveMinX = nextMinX;
            s_natureActiveMaxX = nextMaxX;
            s_natureActiveMinY = nextMinY;
            s_natureActiveMaxY = nextMaxY;
            s_natureInteractionHasData = (nextMinX <= nextMaxX);
        }
        return;
    }

    // A texture containing only wind still belongs to the previous origin.
    // Force a refresh even when there is no persistent trampling state.
    if (s_natureLastUploadHadWind || s_natureInteractionDirty)
        s_natureInteractionScrolled = true;
    if (abs(shiftX) >= N || abs(shiftY) >= N)
    {
        const bool hadActiveState = s_natureInteractionHasData || s_natureForceAwake;
        if (hadActiveState)
        {
            for (int i = 0; i < NATURE_INTERACTION_PIXEL_COUNT; i++)
                s_natureInteractionPixels[i] = empty;
            memset(s_natureInteractionBend, 0, sizeof(s_natureInteractionBend));
            memset(s_natureForceBend, 0, sizeof(s_natureForceBend));
            memset(s_natureForceVelocity, 0, sizeof(s_natureForceVelocity));
            s_natureInteractionScrolled = true;
            s_natureInteractionDirty = true;
        }
        for (int i = 0; i < NATURE_INTERACTION_PIXEL_COUNT; i++)
            s_natureCellGroundY[i] = NATURE_GROUND_Y_INVALID;

        s_natureActiveMinX = N;
        s_natureActiveMaxX = -1;
        s_natureActiveMinY = N;
        s_natureActiveMaxY = -1;
        s_natureAwakeMinX = N;
        s_natureAwakeMaxX = -1;
        s_natureAwakeMinY = N;
        s_natureAwakeMaxY = -1;
        s_natureInteractionHasData = false;
        s_natureForceAwake = false;
        s_natureInteractionCenter = newCenter;
        return;
    }

    Nature_ScrollFloatGrid(s_natureCellGroundY, s_natureCellGroundYScratch, shiftX, shiftY, NATURE_GROUND_Y_INVALID);

    if (!s_natureInteractionHasData && !s_natureForceAwake)
    {
        s_natureInteractionCenter = newCenter;
        return;
    }

    s_natureInteractionScrolled = true;
    s_natureInteractionDirty = true;

    if (s_natureForceAwake)
    {
        Nature_ScrollVec2Grid(s_natureForceBend, s_natureForceBendScratch, shiftX, shiftY);
        Nature_ScrollVec2Grid(s_natureForceVelocity, s_natureForceVelocityScratch, shiftX, shiftY);
        s_natureAwakeMinX -= shiftX;
        s_natureAwakeMaxX -= shiftX;
        s_natureAwakeMinY -= shiftY;
        s_natureAwakeMaxY -= shiftY;
        if (s_natureAwakeMinX < 0)
            s_natureAwakeMinX = 0;
        if (s_natureAwakeMaxX >= N)
            s_natureAwakeMaxX = N - 1;
        if (s_natureAwakeMinY < 0)
            s_natureAwakeMinY = 0;
        if (s_natureAwakeMaxY >= N)
            s_natureAwakeMaxY = N - 1;
        if (s_natureAwakeMinX > s_natureAwakeMaxX || s_natureAwakeMinY > s_natureAwakeMaxY)
        {
            s_natureForceAwake = false;
            s_natureAwakeMinX = N;
            s_natureAwakeMaxX = -1;
            s_natureAwakeMinY = N;
            s_natureAwakeMaxY = -1;
        }
    }

    if (s_natureInteractionHasData)
    {
        for (int i = 0; i < NATURE_INTERACTION_PIXEL_COUNT; i++)
            s_natureInteractionScratch[i] = empty;
        memset(s_natureInteractionBendScratch, 0, sizeof(s_natureInteractionBendScratch));

        int y0 = s_natureActiveMinY - shiftY;
        int y1 = s_natureActiveMaxY - shiftY;
        int x0 = s_natureActiveMinX - shiftX;
        int x1 = s_natureActiveMaxX - shiftX;
        if (y0 < 0)
            y0 = 0;
        if (y1 >= N)
            y1 = N - 1;
        if (x0 < 0)
            x0 = 0;
        if (x1 >= N)
            x1 = N - 1;

        int nextMinX = N, nextMaxX = -1;
        int nextMinY = N, nextMaxY = -1;
        for (int y = y0; y <= y1; y++)
        {
            const int dstRow = y * N;
            const int srcRow = (y + shiftY) * N;
            for (int x = x0; x <= x1; x++)
            {
                const int src = srcRow + (x + shiftX);
                float bf = s_natureInteractionBend[src];
                if (bf > 0.0f)
                {
                    bf *= decay;
                    if (bf >= kClearThreshold)
                    {
                        const int dst = dstRow + x;
                        Color value = s_natureInteractionPixels[src];
                        value.b = (unsigned char)(bf * 255.0f + 0.5f);
                        s_natureInteractionScratch[dst] = value;
                        s_natureInteractionBendScratch[dst] = bf;
                        if (x < nextMinX)
                            nextMinX = x;
                        if (x > nextMaxX)
                            nextMaxX = x;
                        if (y < nextMinY)
                            nextMinY = y;
                        if (y > nextMaxY)
                            nextMaxY = y;
                    }
                }
            }
        }
        memcpy(s_natureInteractionPixels, s_natureInteractionScratch, sizeof(s_natureInteractionPixels));
        memcpy(s_natureInteractionBend, s_natureInteractionBendScratch, sizeof(s_natureInteractionBend));
        s_natureActiveMinX = nextMinX;
        s_natureActiveMaxX = nextMaxX;
        s_natureActiveMinY = nextMinY;
        s_natureActiveMaxY = nextMaxY;
        s_natureInteractionHasData = (nextMinX <= nextMaxX);
    }

    s_natureInteractionCenter = newCenter;
}

void MapProp_BeginNatureInteraction(Vector3 focus, float dt)
{
    Nature_InitInteraction();
    s_natureForceDt = isfinite(dt) ? fminf(fmaxf(dt, 0.0f), 0.1f) : 0.0f;
    MapProp_UpdateSurfaceStateZones(s_natureForceDt);
    s_natureInteractionUploadTimer += s_natureForceDt;
    s_natureInteractionScrolled = false;
    s_natureInteractorAddedThisFrame = false;
    if (!s_natureInteractionReady)
        return;

    // Previous means last rendered (wind + trampling), not the CPU simulation
    // which may be several steps ahead of the 20/30 Hz upload rate.
    s_naturePrevInteractionCenter = s_natureInteractionCenter;
    s_natureInteractionSwapped = false;

    const float cellSize = kNatureInteractionWorldSize / NATURE_INTERACTION_RESOLUTION;
    const float invCellSize = (float)NATURE_INTERACTION_RESOLUTION / kNatureInteractionWorldSize;
    const Vector2 snappedCenter = {
        isfinite(focus.x) ? (roundf(focus.x * invCellSize) * cellSize) : s_natureInteractionCenter.x,
        isfinite(focus.z) ? (roundf(focus.z * invCellSize) * cellSize) : s_natureInteractionCenter.y,
    };
    s_natureRequestedFocusCenter = snappedCenter;
    Nature_ScrollAndDecayInteraction(snappedCenter, s_natureForceDt);

    // Chỉ xóa đúng vùng s_natureWindAccum đã ghi ở frame trước
    if (s_natureWindAccumDirty)
    {
        if (s_natureWindMinX <= s_natureWindMaxX)
        {
            const size_t rowSpanBytes = (size_t)(s_natureWindMaxX - s_natureWindMinX + 1) * sizeof(Vector2);
            for (int y = s_natureWindMinY; y <= s_natureWindMaxY; y++)
                memset(&s_natureWindAccum[y * NATURE_INTERACTION_RESOLUTION + s_natureWindMinX], 0, rowSpanBytes);
        }
        s_natureWindMinX = NATURE_INTERACTION_RESOLUTION;
        s_natureWindMaxX = -1;
        s_natureWindMinY = NATURE_INTERACTION_RESOLUTION;
        s_natureWindMaxY = -1;
        s_natureWindAccumDirty = false;
    }

    s_natureWindReceiverReady = false;
    s_natureWindImpactEnabled = false;
    s_natureInteractionOpen = true;
}

void MapProp_AddNatureInteractor(Vector3 position, float radius, float strength)
{
    if (!s_natureInteractionOpen || !(radius > 0.0f) || !(strength > 0.0f) ||
        !isfinite(position.x) || !isfinite(position.z) ||
        !isfinite(radius) || !isfinite(strength))
        return;
    const float cellSize = kNatureInteractionWorldSize / NATURE_INTERACTION_RESOLUTION;
    const float invCellSize = (float)NATURE_INTERACTION_RESOLUTION / kNatureInteractionWorldSize;
    const float halfSize = kNatureInteractionWorldSize * 0.5f;
    const float originX = s_natureInteractionCenter.x - halfSize;
    const float originZ = s_natureInteractionCenter.y - halfSize;

    int minX, maxX, minY, maxY;
    if (!Nature_ClipGridRect((double)position.x - radius, (double)position.x + radius,
                             (double)position.z - radius, (double)position.z + radius,
                             originX, originZ, invCellSize, &minX, &maxX, &minY, &maxY))
        return;
    s_natureInteractorAddedThisFrame = true;

    Vector2 velDir = {0.0f, 0.0f};
    float velWeight = 0.0f;
    if (s_hasLastInteractorXZ)
    {
        const float mdx = position.x - s_lastInteractorXZ.x;
        const float mdz = position.z - s_lastInteractorXZ.y;
        const float mDist = hypotf(mdx, mdz);
        if (mDist > 0.015f && mDist < 4.0f)
        {
            velDir.x = mdx / mDist;
            velDir.y = mdz / mDist;
            velWeight = fminf(0.55f, mDist * 3.5f);
        }
    }
    s_lastInteractorXZ = (Vector2){position.x, position.z};
    s_hasLastInteractorXZ = true;

    const float radiusSq = radius * radius;
    const float invRadius = 1.0f / radius;
    const float strengthNorm = fminf(strength * (1.0f / kNatureInteractionMaxBend), 1.0f);

    for (int y = minY; y <= maxY; y++)
    {
        const float worldZ = originZ + ((float)y + 0.5f) * cellSize;
        const float dz = worldZ - position.z;
        const float dzSq = dz * dz;
        if (dzSq >= radiusSq)
            continue;
        const int row = y * NATURE_INTERACTION_RESOLUTION;
        for (int x = minX; x <= maxX; x++)
        {
            const float worldX = originX + ((float)x + 0.5f) * cellSize;
            const float dx = worldX - position.x;
            const float distSq = dx * dx + dzSq;
            if (distSq >= radiusSq)
                continue;
            const float distance = sqrtf(distSq);
            float falloff = 1.0f - (isfinite(invRadius) ? distance * invRadius : distance / radius);
            falloff *= falloff;
            const float bend = strengthNorm * falloff;
            const int idx = row + x;
            if (bend <= s_natureInteractionBend[idx])
                continue;
            const unsigned char encodedBend = (unsigned char)(bend * 255.0f + 0.5f);
            if (encodedBend == 0)
                continue;

            s_natureInteractionBend[idx] = bend;
            Color *pixel = &s_natureInteractionPixels[idx];
            const float inverseDistance = (distance > 0.0001f) ? (1.0f / distance) : 0.0f;
            // Blend radial parting with character travel direction so grass sweeps naturally along strides
            float pushX = dx * inverseDistance + velDir.x * velWeight;
            float pushZ = dz * inverseDistance + velDir.y * velWeight;
            const float pLen = hypotf(pushX, pushZ);
            if (pLen > 0.0001f) { pushX /= pLen; pushZ /= pLen; }
            pixel->r = (unsigned char)((pushX * 0.5f + 0.5f) * 255.0f + 0.5f);
            pixel->g = (unsigned char)((pushZ * 0.5f + 0.5f) * 255.0f + 0.5f);
            pixel->b = encodedBend;
            pixel->a = 255;

            if (x < s_natureActiveMinX)
                s_natureActiveMinX = x;
            if (x > s_natureActiveMaxX)
                s_natureActiveMaxX = x;
            if (y < s_natureActiveMinY)
                s_natureActiveMinY = y;
            if (y > s_natureActiveMaxY)
                s_natureActiveMaxY = y;
            s_natureInteractionDirty = true;
            s_natureInteractionHasData = true;
        }
    }
}

static int Nature_UpdateDominantWindImpact(const VorticleData *vorticles,
                                           int vorticleCount, float time)
{
    int strongestFocus = -1;
    int directImpact = -1;
    float strongestFocusScore = 0.0f;
    float directImpactScore = 0.0f;
    for (int i = 0; i < vorticleCount; i++)
    {
        const VorticleData *vorticle = &vorticles[i];
        if (!vorticle->active || !(vorticle->radius > 0.0f) || !isfinite(vorticle->radius) ||
            !isfinite(vorticle->strength) || !isfinite(vorticle->position.x) ||
            !isfinite(vorticle->position.y) || !isfinite(vorticle->position.z))
            continue;
        const float lifetimeWeight = (vorticle->maxLifetime > 0.0001f)
                                         ? fmaxf(0.0f, vorticle->lifetime / vorticle->maxLifetime)
                                         : 1.0f;
        const float score = fabsf(vorticle->strength) * lifetimeWeight;
        if (score > strongestFocusScore)
        {
            strongestFocusScore = score;
            strongestFocus = i;
        }
        const bool supportsAnalyticDirection =
            (vorticle->type == VORTICLE_LINEAR_GUST ||
             vorticle->type == VORTICLE_RADIAL_BLAST);
        if (supportsAnalyticDirection && score > directImpactScore)
        {
            directImpactScore = score;
            directImpact = i;
        }
    }
    if (strongestFocus < 0)
    {
        if (Nature_WindTraceEnabled() && s_natureWindTraceDominantSlot >= 0)
            TraceLog(LOG_INFO, "[WIND_TRACE] vegetation_receiver end");
        s_natureWindTraceDominantSlot = -1;
        s_natureWindTraceVisibleUploaded = false;
        s_natureWindTraceShadowUploaded = false;
        return -1;
    }

    if (!s_natureInteractorAddedThisFrame && !s_natureInteractionHasData &&
        !s_natureForceAwake && strongestFocus != directImpact)
    {
        const float cellSize = kNatureInteractionWorldSize / NATURE_INTERACTION_RESOLUTION;
        const float invCellSize = (float)NATURE_INTERACTION_RESOLUTION / kNatureInteractionWorldSize;
        const VorticleData *focus = &vorticles[strongestFocus];
        if (isfinite(focus->position.x) && isfinite(focus->position.z))
        {
            const Vector2 windCenter = {
                roundf(focus->position.x * invCellSize) * cellSize,
                roundf(focus->position.z * invCellSize) * cellSize,
            };
            Nature_ScrollAndDecayInteraction(windCenter, 0.0f);
        }
    }

    if (directImpact < 0)
    {
        s_natureWindImpactEnabled = false;
        return -1;
    }
    const VorticleData *source = &vorticles[directImpact];

    const Vector3 directionSample = {
        source->position.x + source->radius * 0.31f,
        source->position.y,
        source->position.z + source->radius * 0.19f,
    };
    const Vector3 velocity = Wind_EvaluateVorticleVelocity(source, directionSample, time);
    const float speedXZ = sqrtf(velocity.x * velocity.x + velocity.z * velocity.z);
    if (speedXZ > 0.0001f)
    {
        const float invSpeed = 1.0f / speedXZ;
        s_natureWindImpactDirection = (Vector2){velocity.x * invSpeed, velocity.z * invSpeed};
    }
    else
    {
        const Vector2 fallback = {source->direction.x, source->direction.z};
        const float fallbackLength = sqrtf(fallback.x * fallback.x + fallback.y * fallback.y);
        s_natureWindImpactDirection = (fallbackLength > 0.0001f)
                                          ? (Vector2){fallback.x / fallbackLength, fallback.y / fallbackLength}
                                          : (Vector2){1.0f, 0.0f};
    }
    const float lifetimeWeight = (source->maxLifetime > 0.0001f)
                                     ? fmaxf(0.0f, source->lifetime / source->maxLifetime)
                                     : 1.0f;
    const float temporalResponse = (source->type == VORTICLE_RADIAL_BLAST)
                                       ? sqrtf(lifetimeWeight)
                                       : lifetimeWeight;
    const float sourceBend = fmaxf(speedXZ,
                                   fabsf(source->strength) * temporalResponse * 0.65f) *
                             kNatureWindBendPerMps;
    s_natureWindImpactCenter = (Vector2){source->position.x, source->position.z};
    s_natureWindImpactType = (int)source->type;
    s_natureWindImpactRadius = source->radius;
    s_natureWindImpactStrength = fminf(sourceBend, kNatureInteractionMaxBend);
    const float age01 = (source->maxLifetime > 0.0001f)
                            ? (1.0f - source->lifetime / source->maxLifetime)
                            : 0.0f;
    s_natureWindImpactAge = fminf(fmaxf(age01, 0.0f), 1.0f);
    s_natureWindImpactEnabled = (s_natureWindImpactStrength > 0.0001f);
    if (Nature_WindTraceEnabled() &&
        (s_natureWindTraceDominantSlot != directImpact ||
         time >= s_natureWindTraceNextTime))
    {
        s_natureWindTraceNextTime = time + 0.5f;
        TraceLog(LOG_INFO,
                 "[WIND_TRACE] vegetation_receiver count=%d focus_slot=%d direct_slot=%d type=%d center=(%.2f,%.2f,%.2f) radius=%.2f bend=%.3f age=%.3f",
                 vorticleCount, strongestFocus, directImpact, (int)source->type,
                 source->position.x, source->position.y, source->position.z,
                 source->radius, s_natureWindImpactStrength,
                 s_natureWindImpactAge);
        s_natureWindTraceVisibleUploaded = false;
        s_natureWindTraceShadowUploaded = false;
    }
    s_natureWindTraceDominantSlot = directImpact;
    return directImpact;
}

// Exact transition for m*x'' + c*x' + k*x = F, with F held constant
// over one substep. Shared coefficients are computed once, not per cell.
typedef struct { float xx, xv, vx, vv, xf, vf; } NatureSpringStep;

static NatureSpringStep Nature_MakeSpringStep(float dt)
{
    const float k = 0.30f;
    const float invMass = 1.0f / kNatureCanopyMassKg;
    const float gamma = 0.5f * 0.018f * invMass;
    const float omega = sqrtf(k * invMass - gamma * gamma);
    const float e = expf(-gamma * dt);
    const float c = cosf(omega * dt), sn = sinf(omega * dt) / omega;
    NatureSpringStep t = {e * (c + gamma * sn), e * sn,
                          -e * k * invMass * sn, e * (c - gamma * sn), 0, 0};
    t.xf = (1.0f - t.xx) / k;
    t.vf = -t.vx / k;
    return t;
}

static inline void Nature_AdvanceAnchoredCellFast(Vector2 *bend, Vector2 *velocity,
                                                  float forceX, float forceZ,
                                                  const NatureSpringStep *t)
{
    const float maxBendSq = kNatureInteractionMaxBend * kNatureInteractionMaxBend;
    if (!isfinite(forceX)) forceX = 0.0f;
    if (!isfinite(forceZ)) forceZ = 0.0f;
    float bx = t->xx * bend->x + t->xv * velocity->x + t->xf * forceX;
    float by = t->xx * bend->y + t->xv * velocity->y + t->xf * forceZ;
    float vx = t->vx * bend->x + t->vv * velocity->x + t->vf * forceX;
    float vy = t->vx * bend->y + t->vv * velocity->y + t->vf * forceZ;
    const float lenSq = bx * bx + by * by;
    if (!isfinite(lenSq) || !isfinite(vx) || !isfinite(vy))
    {
        *bend = (Vector2){0}; *velocity = (Vector2){0};
        return;
    }
    if (lenSq > maxBendSq)
    {
        const float invLen = 1.0f / sqrtf(lenSq);
        const float nx = bx * invLen, ny = by * invLen;
        bx = nx * kNatureInteractionMaxBend;
        by = ny * kNatureInteractionMaxBend;
        const float outwardSpeed = vx * nx + vy * ny;
        if (outwardSpeed > 0.0f) { vx -= nx * outwardSpeed; vy -= ny * outwardSpeed; }
    }
    *bend = (Vector2){bx, by};
    *velocity = (Vector2){vx, vy};
}

static inline Vector3 Nature_AnchoredAirForce(Vector3 velocity, Vector3 airflow, float dt, float invDt)
{
    const float airSpeed2 = airflow.x * airflow.x + airflow.y * airflow.y + airflow.z * airflow.z;
    if (airSpeed2 <= 0.00000001f)
        return (Vector3){0};
    const Vector3 relative = {airflow.x - velocity.x, airflow.y - velocity.y, airflow.z - velocity.z};
    const float speed = sqrtf(relative.x * relative.x + relative.y * relative.y + relative.z * relative.z);
    // 0.5 * 1.225 (airDensityKgM3) * 1.2 (dragCoeff) * (kNatureWindSampleHeight * 0.012)
    const float drag = 0.5f * 1.225f * 1.2f * (kNatureWindSampleHeight * 0.012f);
    float forceScale = drag * speed;
    if (dt > 0.0f)
    {
        const float denominator = 1.0f + sqrtf(1.0f + 4.0f * drag * speed * dt * (1.0f / kNatureCanopyMassKg));
        forceScale = 4.0f * drag * speed * (dt * invDt) / (denominator * denominator);
    }
    return (Vector3){relative.x * forceScale, relative.y * forceScale, relative.z * forceScale};
}

static void Nature_AddAnchoredMotion(void)
{
    Vector3 minimum = {0}, maximum = {0};
    bool fieldsActive = MotionFields_GetAnchoredBounds(MOTION_RECEIVER_FOLIAGE, &minimum, &maximum);
    if (fieldsActive && (!isfinite(minimum.x) || !isfinite(minimum.z) ||
                         !isfinite(maximum.x) || !isfinite(maximum.z) ||
                         minimum.x > maximum.x || minimum.z > maximum.z))
        fieldsActive = false;
    if (!fieldsActive && !s_natureForceAwake)
        return;

    const int N = NATURE_INTERACTION_RESOLUTION;
    const float cellSize = kNatureInteractionWorldSize / (float)N;
    const float invCellSize = (float)N / kNatureInteractionWorldSize;
    const float halfSize = kNatureInteractionWorldSize * 0.5f;
    const float originX = s_natureInteractionCenter.x - halfSize;
    const float originZ = s_natureInteractionCenter.y - halfSize;

    const GfxQuality q = GfxQuality_Get();
    const int maxSubsteps = (q >= GFX_HIGH) ? 4 : (q == GFX_MED ? 2 : 1);
    const bool traceEnabled = Nature_WindTraceEnabled();

    int steps = (int)ceilf(s_natureForceDt * 120.0f);
    if (steps < 1)
        steps = 1;
    if (steps > maxSubsteps)
        steps = maxSubsteps;
    const float rawStep = (s_natureForceDt > 1e-6f) ? (s_natureForceDt / (float)steps) : 0.0f;
    // Exact spring transition allows the full bounded frame dt even on LOW.
    const float clampedStep = rawStep;
    const float invStep = (clampedStep > 1e-6f) ? (1.0f / clampedStep) : 0.0f;
    const NatureSpringStep spring = Nature_MakeSpringStep(clampedStep);

    int gridMinX = N, gridMaxX = -1, gridMinY = N, gridMaxY = -1;
    const double padMinX = (double)minimum.x - kNatureInteractionMaxBend;
    const double padMaxX = (double)maximum.x + kNatureInteractionMaxBend;
    const double padMinZ = (double)minimum.z - kNatureInteractionMaxBend;
    const double padMaxZ = (double)maximum.z + kNatureInteractionMaxBend;
    int fx0, fx1, fz0, fz1;
    fieldsActive = fieldsActive && Nature_ClipGridRect(padMinX, padMaxX, padMinZ, padMaxZ,
                                                      originX, originZ, invCellSize,
                                                      &fx0, &fx1, &fz0, &fz1);
    if (fieldsActive) { gridMinX = fx0; gridMaxX = fx1; gridMinY = fz0; gridMaxY = fz1; }
    if (s_natureForceAwake)
    {
        if (s_natureAwakeMinX < gridMinX) gridMinX = s_natureAwakeMinX;
        if (s_natureAwakeMaxX > gridMaxX) gridMaxX = s_natureAwakeMaxX;
        if (s_natureAwakeMinY < gridMinY) gridMinY = s_natureAwakeMinY;
        if (s_natureAwakeMaxY > gridMaxY) gridMaxY = s_natureAwakeMaxY;
    }
    if (gridMinX > gridMaxX || gridMinY > gridMaxY) return;

    bool awake = false;
    float maxBend = 0.0f;
    int queryCells = 0;
    int nextAwakeMinX = N, nextAwakeMaxX = -1;
    int nextAwakeMinY = N, nextAwakeMaxY = -1;

    const BodyPhysicalProperties kBody = {
        .massKg = kNatureCanopyMassKg,
        .projectedAreaM2 = kNatureWindSampleHeight * 0.012f,
        .dragCoefficient = 1.2f,
    };
    const MediumProperties kMedium = {
        .densityKgM3 = 1.225f,
        .gravityMps2 = {0.0f, -9.81f, 0.0f},
    };
    const ReceiverConstraints kConstraints = {
        .mode = RECEIVER_ROOTED,
        .permittedAxes = {1.0f, 0.0f, 1.0f},
    };

    for (int y = gridMinY; y <= gridMaxY; y++)
    {
        const float rootZ = originZ + ((float)y + 0.5f) * cellSize;
        const bool inBoundsZ = fieldsActive && (rootZ >= padMinZ) && (rootZ <= padMaxZ);
        const int rowOffset = y * N;
        for (int x = gridMinX; x <= gridMaxX; x++)
        {
            const int index = rowOffset + x;
            Vector2 *bend = &s_natureForceBend[index];
            Vector2 *velocity = &s_natureForceVelocity[index];
            const float rootX = originX + ((float)x + 0.5f) * cellSize;
            const bool inBounds = inBoundsZ && (rootX >= padMinX) && (rootX <= padMaxX);
            const float stateSize = fabsf(bend->x) + fabsf(bend->y) + fabsf(velocity->x) + fabsf(velocity->y);
            if (!inBounds && stateSize < 0.001f)
            {
                *bend = (Vector2){0};
                *velocity = (Vector2){0};
                continue;
            }
            if (inBounds)
                queryCells++;

            if (clampedStep > 1e-6f)
            {
                if (inBounds)
                {
                    const float groundY = Nature_GetCachedCellGroundY(index, rootX, rootZ);
                    if (!isfinite(groundY))
                    {
                        // A missing receiver must still relax an existing bend.
                        for (int substep = 0; substep < steps; substep++)
                            Nature_AdvanceAnchoredCellFast(bend, velocity, 0.0f, 0.0f, &spring);
                    }
                    else
                    {
                        const float rootY = groundY + kNatureWindSampleHeight;
                        for (int substep = 0; substep < steps; substep++)
                        {
                            FieldSample sample = {0};
                            const Vector3 tipVelocity = {velocity->x, 0.0f, velocity->y};
                            const Vector3 position = {rootX + bend->x, rootY, rootZ + bend->y};
                            const float substepOffset = -(float)(steps - substep) * clampedStep;
                            MotionFields_SampleBodyAtOffset(position, tipVelocity, &kBody, &kMedium,
                                                            &kConstraints, clampedStep, substepOffset,
                                                            MOTION_RECEIVER_FOLIAGE, NULL, &sample);
                            const Vector3 airForce = sample.hasDragForce
                                                         ? (Vector3){0}
                                                         : Nature_AnchoredAirForce(tipVelocity, sample.mediumVelocityMps, clampedStep, invStep);
                            const float fx = sample.forceNewtons.x + airForce.x + sample.accelerationMps2.x * kNatureCanopyMassKg;
                            const float fz = sample.forceNewtons.z + airForce.z + sample.accelerationMps2.z * kNatureCanopyMassKg;
                            Nature_AdvanceAnchoredCellFast(bend, velocity, fx, fz, &spring);
                        }
                    }
                }
                else
                {
                    // Pure damped spring recovery outside active motion fields (zero ground query / field sample)
                    for (int substep = 0; substep < steps; substep++)
                        Nature_AdvanceAnchoredCellFast(bend, velocity, 0.0f, 0.0f, &spring);
                }
            }

            if (traceEnabled)
                maxBend = fmaxf(maxBend, sqrtf(bend->x * bend->x + bend->y * bend->y));

            const bool cellAwake = (fabsf(bend->x) + fabsf(bend->y) + fabsf(velocity->x) + fabsf(velocity->y)) >= 0.001f;
            if (cellAwake)
            {
                awake = true;
                if (x < nextAwakeMinX)
                    nextAwakeMinX = x;
                if (x > nextAwakeMaxX)
                    nextAwakeMaxX = x;
                if (y < nextAwakeMinY)
                    nextAwakeMinY = y;
                if (y > nextAwakeMaxY)
                    nextAwakeMaxY = y;
            }
            else
            {
                *bend = (Vector2){0};
                *velocity = (Vector2){0};
            }

            if (bend->x * bend->x + bend->y * bend->y > 1e-8f)
            {
                s_natureWindAccum[index].x += bend->x;
                s_natureWindAccum[index].y += bend->y;
                if (x < s_natureWindMinX)
                    s_natureWindMinX = x;
                if (x > s_natureWindMaxX)
                    s_natureWindMaxX = x;
                if (y < s_natureWindMinY)
                    s_natureWindMinY = y;
                if (y > s_natureWindMaxY)
                    s_natureWindMaxY = y;
                s_natureWindAccumDirty = true;
                s_natureInteractionDirty = true;
            }
        }
    }

    s_natureForceAwake = awake;
    if (awake)
    {
        s_natureAwakeMinX = nextAwakeMinX;
        s_natureAwakeMaxX = nextAwakeMaxX;
        s_natureAwakeMinY = nextAwakeMinY;
        s_natureAwakeMaxY = nextAwakeMaxY;
    }
    else
    {
        s_natureAwakeMinX = N;
        s_natureAwakeMaxX = -1;
        s_natureAwakeMinY = N;
        s_natureAwakeMaxY = -1;
    }

    if (traceEnabled)
    {
        static float traceElapsed = 0.5f;
        traceElapsed += s_natureForceDt;
        if (traceElapsed >= 0.5f)
        {
            TraceLog(LOG_INFO, "[MOTION] rooted_canopy fields=%d cells=%d max_tip_bend_m=%.3f awake=%d",
                     fieldsActive, queryCells, maxBend, awake);
            traceElapsed = 0.0f;
        }
    }
}

void MapProp_AddNatureWindVorticles(float time)
{
    if (!s_natureInteractionOpen)
        return;

    s_natureWindMacro = Wind_GetMacro();
    s_natureWindReceiverReady = true;
    const double cacheStart = Nature_WindTraceEnabled() ? GetTime() : 0.0;
    Nature_UpdateMacroCache(time);
    if (Nature_WindTraceEnabled())
    {
        static double totalMs = 0.0;
        static int samples = 0;
        totalMs += (GetTime() - cacheStart) * 1000.0;
        if (++samples == 60)
        {
            TraceLog(LOG_INFO, "NATURE_MACRO_CACHE: enabled=%d samples=%d avg_cpu_ms=%.3f resolution=%d world_size=%.1f",
                     s_natureMacroReady, samples, totalMs / samples,
                     NATURE_MACRO_RESOLUTION, kNatureMacroWorldSize);
            totalMs = 0.0;
            samples = 0;
        }
    }

    int vorticleCount = 0;
    const VorticleData *vorticles = Wind_GetActiveVorticles(&vorticleCount);
    if (!vorticles || vorticleCount < 0) vorticleCount = 0;
    const int publishedCount = Wind_GetPublishedMotionAirflowCount();
    Vector3 motionFoliageLo = {0}, motionFoliageHi = {0};
    const bool hasFoliageMotion = MotionFields_GetAnchoredBounds(
        MOTION_RECEIVER_FOLIAGE, &motionFoliageLo, &motionFoliageHi);
    const int directImpact = Nature_UpdateDominantWindImpact(vorticles, vorticleCount, time);

    const float cellSize = kNatureInteractionWorldSize / NATURE_INTERACTION_RESOLUTION;
    const float invCellSize = (float)NATURE_INTERACTION_RESOLUTION / kNatureInteractionWorldSize;
    const float halfSize = kNatureInteractionWorldSize * 0.5f;
    const float fieldMinX = s_natureInteractionCenter.x - halfSize;
    const float fieldMinZ = s_natureInteractionCenter.y - halfSize;

    for (int i = 0; i < vorticleCount; i++)
    {
        if (hasFoliageMotion && i < publishedCount)
            continue;
        const VorticleData *vorticle = &vorticles[i];
        if (i == directImpact || !vorticle->active || !(vorticle->radius > 0.0f) ||
            !isfinite(vorticle->radius) || !isfinite(vorticle->strength) ||
            !isfinite(vorticle->position.y))
            continue;
        int minX, maxX, minY, maxY;
        if (!Nature_ClipGridRect((double)vorticle->position.x - vorticle->radius,
                                 (double)vorticle->position.x + vorticle->radius,
                                 (double)vorticle->position.z - vorticle->radius,
                                 (double)vorticle->position.z + vorticle->radius,
                                 fieldMinX, fieldMinZ, invCellSize,
                                 &minX, &maxX, &minY, &maxY))
            continue;

        const float vRadSq = vorticle->radius * vorticle->radius;
        for (int y = minY; y <= maxY; y++)
        {
            const float sampleZ = fieldMinZ + ((float)y + 0.5f) * cellSize;
            const float dz = sampleZ - vorticle->position.z;
            const float dzSq = dz * dz;
            if (dzSq >= vRadSq)
                continue;

            const int rowOffset = y * NATURE_INTERACTION_RESOLUTION;
            for (int x = minX; x <= maxX; x++)
            {
                const float sampleX = fieldMinX + ((float)x + 0.5f) * cellSize;
                const float dx = sampleX - vorticle->position.x;
                if (dx * dx + dzSq >= vRadSq)
                    continue;

                const int cellIdx = rowOffset + x;
                const float groundY = Nature_GetCachedCellGroundY(cellIdx, sampleX, sampleZ);
                if (!isfinite(groundY))
                    continue;
                const Vector3 samplePosition = {sampleX, groundY + kNatureWindSampleHeight, sampleZ};
                const Vector3 airVelocity = Wind_EvaluateVorticleVelocity(vorticle, samplePosition, time);
                const float speedXZSq = airVelocity.x * airVelocity.x + airVelocity.z * airVelocity.z;
                if (!isfinite(speedXZSq) || speedXZSq <= 1e-8f)
                    continue;
                s_natureWindAccum[cellIdx].x += airVelocity.x * kNatureWindBendPerMps;
                s_natureWindAccum[cellIdx].y += airVelocity.z * kNatureWindBendPerMps;
                if (x < s_natureWindMinX)
                    s_natureWindMinX = x;
                if (x > s_natureWindMaxX)
                    s_natureWindMaxX = x;
                if (y < s_natureWindMinY)
                    s_natureWindMinY = y;
                if (y > s_natureWindMaxY)
                    s_natureWindMaxY = y;
                s_natureWindAccumDirty = true;
                s_natureInteractionDirty = true;
            }
        }
    }
    Nature_AddAnchoredMotion();
}

static void Nature_UploadInteractionPixels(const Color *pixels)
{
    static Color uploaded[NATURE_INTERACTION_RESOLUTION * NATURE_INTERACTION_RESOLUTION];

    // Retain all simulation steps. Only the texture write can be omitted.
    if (s_natureInteractionUploadValid && memcmp(uploaded, pixels, sizeof(uploaded)) == 0)
        return;
    if (s_naturePrevInteractionReady && !s_natureInteractionSwapped)
    {
        const Texture2D old = s_natureInteractionTexture;
        s_natureInteractionTexture = s_naturePrevInteractionTexture;
        s_naturePrevInteractionTexture = old;
        s_natureInteractionSwapped = true;
    }
    UpdateTexture(s_natureInteractionTexture, pixels);
    memcpy(uploaded, pixels, sizeof(uploaded));
}

void MapProp_EndNatureInteraction(void)
{
    if (!s_natureInteractionOpen || !s_natureInteractionReady)
        return;

    const bool hasActiveWind = s_natureWindAccumDirty && (s_natureWindMinX <= s_natureWindMaxX);
    const bool windJustCleared = s_natureLastUploadHadWind && !hasActiveWind;
    const float uploadInterval = (GfxQuality_Get() >= GFX_HIGH) ? (1.0f / 30.0f) : (1.0f / 20.0f);
    const bool shouldUpload = !s_natureInteractionUploadValid ||
                              s_natureInteractionScrolled ||
                              windJustCleared ||
                              (s_natureInteractionDirty && s_natureInteractionUploadTimer >= uploadInterval);

    if (shouldUpload)
    {
        if (!hasActiveWind)
        {
            Nature_UploadInteractionPixels(s_natureInteractionPixels);
            s_natureInteractionUploadValid = true;
            s_natureLastUploadHadWind = false;
        }
        else
        {
            memcpy(s_natureInteractionScratch, s_natureInteractionPixels, sizeof(s_natureInteractionPixels));
            const int minX = (s_natureWindMinX >= 0) ? s_natureWindMinX : 0;
            const int maxX = (s_natureWindMaxX < NATURE_INTERACTION_RESOLUTION) ? s_natureWindMaxX : (NATURE_INTERACTION_RESOLUTION - 1);
            const int minY = (s_natureWindMinY >= 0) ? s_natureWindMinY : 0;
            const int maxY = (s_natureWindMaxY < NATURE_INTERACTION_RESOLUTION) ? s_natureWindMaxY : (NATURE_INTERACTION_RESOLUTION - 1);

            for (int y = minY; y <= maxY; y++)
            {
                const int row = y * NATURE_INTERACTION_RESOLUTION;
                for (int x = minX; x <= maxX; x++)
                {
                    const int i = row + x;
                    const Vector2 windBend = s_natureWindAccum[i];
                    if (windBend.x * windBend.x + windBend.y * windBend.y <= 1e-8f)
                        continue;
                    const Color pInt = s_natureInteractionPixels[i];
                    if (pInt.b == 0)
                    {
                        s_natureInteractionScratch[i] = Nature_EncodeInteractionPixel(windBend);
                    }
                    else
                    {
                        const Vector2 interactionBend = Nature_DecodeInteractionPixel(pInt);
                        s_natureInteractionScratch[i] = Nature_EncodeInteractionPixel((Vector2){
                            interactionBend.x + windBend.x,
                            interactionBend.y + windBend.y,
                        });
                    }
                }
            }
            Nature_UploadInteractionPixels(s_natureInteractionScratch);
            s_natureInteractionUploadValid = true;
            s_natureLastUploadHadWind = true;
        }
        s_natureInteractionDirty = false;
        s_natureInteractionUploadTimer = 0.0f;
    }
    if (!s_natureInteractorAddedThisFrame) s_hasLastInteractorXZ = false;
    s_natureInteractionOpen = false;
}

void MapProp_ClearNatureInteraction(void)
{
    const Color empty = Nature_EmptyInteractionPixel();
    for (int i = 0; i < NATURE_INTERACTION_PIXEL_COUNT; i++)
    {
        s_natureInteractionPixels[i] = empty;
        s_natureInteractionScratch[i] = empty;
        s_natureInteractionBend[i] = 0.0f;
        s_natureInteractionBendScratch[i] = 0.0f;
        s_natureWindAccum[i] = (Vector2){0.0f, 0.0f};
        s_natureCellGroundY[i] = NATURE_GROUND_Y_INVALID;
    }
    if (s_natureInteractionReady)
        UnloadTexture(s_natureInteractionTexture);
    if (s_naturePrevInteractionReady)
        UnloadTexture(s_naturePrevInteractionTexture);
    s_natureInteractionTexture = (Texture2D){0};
    s_naturePrevInteractionTexture = (Texture2D){0};
    s_naturePrevInteractionReady = false;
    s_natureInteractionSwapped = false;
    s_hasLastInteractorXZ = false;
    s_natureInteractionUploadValid = false;
    s_natureInteractionDirty = false;
    s_natureInteractionScrolled = false;
    s_natureInteractionHasData = false;
    s_natureWindAccumDirty = false;
    s_natureLastUploadHadWind = false;
    s_natureInteractorAddedThisFrame = false;
    s_natureInteractionUploadTimer = 0.0f;
    s_natureActiveMinX = NATURE_INTERACTION_RESOLUTION;
    s_natureActiveMaxX = -1;
    s_natureActiveMinY = NATURE_INTERACTION_RESOLUTION;
    s_natureActiveMaxY = -1;
    s_natureWindMinX = NATURE_INTERACTION_RESOLUTION;
    s_natureWindMaxX = -1;
    s_natureWindMinY = NATURE_INTERACTION_RESOLUTION;
    s_natureWindMaxY = -1;
    s_natureAwakeMinX = NATURE_INTERACTION_RESOLUTION;
    s_natureAwakeMaxX = -1;
    s_natureAwakeMinY = NATURE_INTERACTION_RESOLUTION;
    s_natureAwakeMaxY = -1;
    if (s_natureMacroTexture.id != 0)
        UnloadTexture(s_natureMacroTexture);
    s_natureMacroTexture = (Texture2D){0};
    s_natureMacroReady = false;
    s_natureMacroVerified = false;
    s_natureMacroRegion = (Vector4){0};
    s_natureInteractionCenter = (Vector2){0};
    s_natureRequestedFocusCenter = (Vector2){0};
    s_natureInteractionReady = false;
    memset(s_natureForceBend, 0, sizeof(s_natureForceBend));
    memset(s_natureForceVelocity, 0, sizeof(s_natureForceVelocity));
    s_natureForceAwake = false;
    s_natureForceDt = 0.0f;
    s_natureInteractionOpen = false;
    s_natureWindReceiverReady = false;
    s_natureWindMacro = (WindMacroConfig){0};
    s_natureWindImpactEnabled = false;
    s_natureWindImpactCenter = (Vector2){0};
    s_natureWindImpactDirection = (Vector2){1.0f, 0.0f};
    s_natureWindImpactType = 0;
    s_natureWindImpactRadius = 0.0f;
    s_natureWindImpactStrength = 0.0f;
    s_natureWindImpactAge = 0.0f;
    s_natureWindTraceDominantSlot = -1;
    s_natureWindTraceVisibleUploaded = false;
    s_natureWindTraceShadowUploaded = false;
    Nature_InvalidateShaderStateCache();
    MapProp_SetGrassState(MAP_GRASS_STATE_LUSH, 0.0f);
    MapProp_ClearGrassBurnZones();
}

#define NATURE_MAX_BURN_ZONES 8
static MapGrassCondition s_natureGrassCondition = {0.0f, 0.0f, 0.0f, 0.65f};
static Vector4 s_natureBurnZones[NATURE_MAX_BURN_ZONES] = {0};
static int s_natureBurnZoneKinds[NATURE_MAX_BURN_ZONES] = {0};
static float s_natureBurnZoneAges[NATURE_MAX_BURN_ZONES] = {0};
static float s_natureBurnZoneDurations[NATURE_MAX_BURN_ZONES] = {0};
static float s_natureBurnZoneBaseStrengths[NATURE_MAX_BURN_ZONES] = {0};
static int s_natureBurnZoneCount = 0;

static inline void Nature_BumpGrassStateVersion(void)
{
    s_natureGrassStateVersion++;
    if (s_natureGrassStateVersion == 0)
        s_natureGrassStateVersion = 1;
}

static MapGrassCondition Nature_ResolveGrassPreset(MapGrassState state, float emberIntensity)
{
    switch (state)
    {
    case MAP_GRASS_STATE_WITHERED:
        return (MapGrassCondition){
            .dryness = 0.50f,
            .scorch = 0.0f,
            .emberIntensity = 0.0f,
            .patchVariation = 0.72f};
    case MAP_GRASS_STATE_DRY:
        return (MapGrassCondition){
            .dryness = 0.96f,
            .scorch = 0.0f,
            .emberIntensity = 0.0f,
            .patchVariation = 0.60f};
    case MAP_GRASS_STATE_SCORCHED:
        return (MapGrassCondition){
            .dryness = 1.0f,
            .scorch = 0.92f,
            .emberIntensity = emberIntensity > 0.0f ? emberIntensity : 0.85f,
            .patchVariation = 0.78f};
    case MAP_GRASS_STATE_LUSH:
    default:
        return (MapGrassCondition){
            .dryness = 0.0f,
            .scorch = 0.0f,
            .emberIntensity = 0.0f,
            .patchVariation = 0.65f};
    }
}

void MapProp_SetGrassState(MapGrassState state, float emberIntensity)
{
    const MapGrassCondition next = Nature_ResolveGrassPreset(state, emberIntensity);
    if (next.dryness == s_natureGrassCondition.dryness &&
        next.scorch == s_natureGrassCondition.scorch &&
        next.emberIntensity == s_natureGrassCondition.emberIntensity &&
        next.patchVariation == s_natureGrassCondition.patchVariation)
        return;
    s_natureGrassCondition = next;
    Nature_BumpGrassStateVersion();
}

void MapProp_SetGrassCondition(MapGrassCondition condition)
{
    condition.dryness = isfinite(condition.dryness) ? fminf(fmaxf(condition.dryness, 0.0f), 1.0f) : 0.0f;
    condition.scorch = isfinite(condition.scorch) ? fminf(fmaxf(condition.scorch, 0.0f), 1.0f) : 0.0f;
    condition.emberIntensity = isfinite(condition.emberIntensity) ? fminf(fmaxf(condition.emberIntensity, 0.0f), 2.5f) : 0.0f;
    condition.patchVariation = isfinite(condition.patchVariation) ? fminf(fmaxf(condition.patchVariation, 0.0f), 1.0f) : 0.65f;
    if (condition.dryness == s_natureGrassCondition.dryness &&
        condition.scorch == s_natureGrassCondition.scorch &&
        condition.emberIntensity == s_natureGrassCondition.emberIntensity &&
        condition.patchVariation == s_natureGrassCondition.patchVariation)
        return;
    s_natureGrassCondition = condition;
    Nature_BumpGrassStateVersion();
}

MapGrassCondition MapProp_GetGrassCondition(void)
{
    return s_natureGrassCondition;
}

void MapProp_ClearGrassBurnZones(void)
{
    if (s_natureBurnZoneCount == 0)
        return;
    s_natureBurnZoneCount = 0;
    memset(s_natureBurnZones, 0, sizeof(s_natureBurnZones));
    memset(s_natureBurnZoneKinds, 0, sizeof(s_natureBurnZoneKinds));
    memset(s_natureBurnZoneAges, 0, sizeof(s_natureBurnZoneAges));
    memset(s_natureBurnZoneDurations, 0, sizeof(s_natureBurnZoneDurations));
    memset(s_natureBurnZoneBaseStrengths, 0, sizeof(s_natureBurnZoneBaseStrengths));
    Nature_BumpGrassStateVersion();
}

void MapProp_AddSurfaceStateZone(Vector3 position, float radius,
                                 MapSurfaceStateKind kind, float strength,
                                 float durationSec)
{
    if (!(radius > 0.05f) || !(strength > 0.001f) ||
        !isfinite(position.x) || !isfinite(position.z) || !isfinite(radius) || !isfinite(strength))
        return;
    const int k = (kind == MAP_SURFACE_FROST) ? 1 : ((kind == MAP_SURFACE_WET) ? 2 : 0);
    const float dur = (isfinite(durationSec) && durationSec > 0.0f) ? durationSec : 0.0f;
    strength = fminf(fmaxf(strength, 0.0f), 1.5f);
    const float mergeRadSq = (radius * 0.35f) * (radius * 0.35f);
    for (int i = 0; i < s_natureBurnZoneCount; i++)
    {
        if (s_natureBurnZoneKinds[i] != k)
            continue;
        const float dx = s_natureBurnZones[i].x - position.x;
        const float dz = s_natureBurnZones[i].y - position.z;
        if (dx * dx + dz * dz < mergeRadSq)
        {
            const float nextR = fmaxf(s_natureBurnZones[i].z, radius);
            const float nextS = fmaxf(s_natureBurnZoneBaseStrengths[i], strength);
            s_natureBurnZones[i].z = nextR;
            s_natureBurnZones[i].w = nextS;
            s_natureBurnZoneBaseStrengths[i] = nextS;
            s_natureBurnZoneAges[i] = 0.0f;
            if (dur == 0.0f || s_natureBurnZoneDurations[i] == 0.0f)
                s_natureBurnZoneDurations[i] = 0.0f;
            else
                s_natureBurnZoneDurations[i] = fmaxf(s_natureBurnZoneDurations[i], dur);
            Nature_BumpGrassStateVersion();
            return;
        }
    }
    int slot = -1;
    if (s_natureBurnZoneCount < NATURE_MAX_BURN_ZONES)
    {
        slot = s_natureBurnZoneCount++;
    }
    else
    {
        slot = 0;
        float minWeight = s_natureBurnZones[0].z * s_natureBurnZones[0].w;
        for (int i = 1; i < NATURE_MAX_BURN_ZONES; i++)
        {
            const float w = s_natureBurnZones[i].z * s_natureBurnZones[i].w;
            if (w < minWeight)
            {
                minWeight = w;
                slot = i;
            }
        }
    }
    s_natureBurnZones[slot] = (Vector4){position.x, position.z, radius, strength};
    s_natureBurnZoneKinds[slot] = k;
    s_natureBurnZoneAges[slot] = 0.0f;
    s_natureBurnZoneDurations[slot] = dur;
    s_natureBurnZoneBaseStrengths[slot] = strength;
    Nature_BumpGrassStateVersion();
}

void MapProp_UpdateSurfaceStateZones(float dt)
{
    if (s_natureBurnZoneCount <= 0 || !(dt > 0.0f) || !isfinite(dt))
        return;
    bool changed = false;
    int dst = 0;
    for (int i = 0; i < s_natureBurnZoneCount; i++)
    {
        const float dur = s_natureBurnZoneDurations[i];
        if (dur > 0.0f)
        {
            s_natureBurnZoneAges[i] += dt;
            if (s_natureBurnZoneAges[i] >= dur)
            {
                changed = true;
                continue;
            }
            const float fadeStart = dur * 0.75f;
            float env = 1.0f;
            if (s_natureBurnZoneAges[i] > fadeStart)
            {
                const float t = (s_natureBurnZoneAges[i] - fadeStart) / fmaxf(dur - fadeStart, 1e-4f);
                env = 1.0f - fminf(fmaxf(t, 0.0f), 1.0f);
            }
            const float newW = s_natureBurnZoneBaseStrengths[i] * env;
            if (fabsf(newW - s_natureBurnZones[i].w) > 0.005f)
            {
                s_natureBurnZones[i].w = newW;
                changed = true;
            }
        }
        if (dst != i)
        {
            s_natureBurnZones[dst] = s_natureBurnZones[i];
            s_natureBurnZoneKinds[dst] = s_natureBurnZoneKinds[i];
            s_natureBurnZoneAges[dst] = s_natureBurnZoneAges[i];
            s_natureBurnZoneDurations[dst] = s_natureBurnZoneDurations[i];
            s_natureBurnZoneBaseStrengths[dst] = s_natureBurnZoneBaseStrengths[i];
        }
        dst++;
    }
    if (dst != s_natureBurnZoneCount)
    {
        s_natureBurnZoneCount = dst;
        changed = true;
    }
    if (changed)
        Nature_BumpGrassStateVersion();
}

void MapProp_AddGrassBurnZone(Vector3 position, float radius, float scorchStrength)
{
    MapProp_AddSurfaceStateZone(position, radius, MAP_SURFACE_SCORCH, scorchStrength, 0.0f);
}

static void Nature_UploadGrassStateUniforms(Shader shader)
{
    NatureShaderLocs *locs = Nature_GetCachedLocsMutable(shader);
    if (locs->lastGrassStateVersion == s_natureGrassStateVersion)
        return;
    locs->lastGrassStateVersion = s_natureGrassStateVersion;

    const Vector4 stateVec = {
        s_natureGrassCondition.dryness,
        s_natureGrassCondition.scorch,
        s_natureGrassCondition.emberIntensity,
        s_natureGrassCondition.patchVariation};
    if (locs->grassStateParams >= 0)
        SetShaderValue(shader, locs->grassStateParams, &stateVec, SHADER_UNIFORM_VEC4);
    if (locs->grassBurnZoneCount >= 0)
        SetShaderValue(shader, locs->grassBurnZoneCount, &s_natureBurnZoneCount, SHADER_UNIFORM_INT);
    if (locs->grassZoneKindMask >= 0)
    {
        int kindMask = 0;
        for (int i = 0; i < s_natureBurnZoneCount && i < NATURE_MAX_BURN_ZONES; i++)
            kindMask |= ((s_natureBurnZoneKinds[i] & 3) << (i * 2));
        SetShaderValue(shader, locs->grassZoneKindMask, &kindMask, SHADER_UNIFORM_INT);
    }
    if (s_natureBurnZoneCount > 0 && locs->grassBurnZones >= 0)
    {
        SetShaderValueV(shader, locs->grassBurnZones, s_natureBurnZones,
                        SHADER_UNIFORM_VEC4, s_natureBurnZoneCount);
    }
}

static inline Color Nature_LerpColor(Color a, Color b, float t)
{
    const float u = (t > 0.0f) ? ((t < 1.0f) ? t : 1.0f) : 0.0f;
    return (Color){
        (unsigned char)((float)a.r + ((float)b.r - (float)a.r) * u + 0.5f),
        (unsigned char)((float)a.g + ((float)b.g - (float)a.g) * u + 0.5f),
        (unsigned char)((float)a.b + ((float)b.b - (float)a.b) * u + 0.5f),
        255};
}

static inline Color Nature_ScaleColor(Color color, float scale)
{
    if (!isfinite(scale) || scale <= 0.0f)
        return (Color){0, 0, 0, 255};
    const float rf = (float)color.r * scale;
    const float gf = (float)color.g * scale;
    const float bf = (float)color.b * scale;
    return (Color){
        (unsigned char)(rf >= 255.0f ? 255 : (int)(rf + 0.5f)),
        (unsigned char)(gf >= 255.0f ? 255 : (int)(gf + 0.5f)),
        (unsigned char)(bf >= 255.0f ? 255 : (int)(bf + 0.5f)),
        255};
}

static Shader Nature_GetShader(bool cutout)
{
    Shader *shader = cutout ? &s_natureCutoutShader : &s_natureOpaqueShader;
    bool *ready = cutout ? &s_natureCutoutShaderReady : &s_natureOpaqueShaderReady;
    if (!*ready || shader->id == 0)
    {
        *shader = ResourceManager_LoadShader(
            "maps/toolkit/shaders/nature_lit.vs",
            cutout ? "maps/toolkit/shaders/nature_lit.fs"
                   : "maps/toolkit/shaders/nature_opaque.fs");
        if (!shader->id || !shader->locs || shader->id == rlGetShaderIdDefault())
            return (Shader){0};
        shader->locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(*shader, "vertexPosition");
        shader->locs[SHADER_LOC_VERTEX_TEXCOORD01] = GetShaderLocationAttrib(*shader, "vertexTexCoord");
        shader->locs[SHADER_LOC_VERTEX_TEXCOORD02] = GetShaderLocationAttrib(*shader, "vertexTexCoord2");
        shader->locs[SHADER_LOC_VERTEX_NORMAL] = GetShaderLocationAttrib(*shader, "vertexNormal");
        shader->locs[SHADER_LOC_VERTEX_COLOR] = GetShaderLocationAttrib(*shader, "vertexColor");
        shader->locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(*shader, "mvp");
        shader->locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(*shader, "matModel");
        shader->locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(*shader, "colDiffuse");
        shader->locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(*shader, "texture0");
        MapShadow_ConfigureShader(*shader);
        VFXLight_RegisterShader(*shader);
        (void)Nature_GetCachedLocs(*shader);
        *ready = true;
    }
    return *shader;
}

static Shader NatureShadow_GetShader(void)
{
    if (!s_natureShadowShaderReady || s_natureShadowShader.id == 0)
    {
        s_natureShadowShader = ResourceManager_LoadShader(
            "maps/toolkit/shaders/nature_shadow.vs",
            "maps/toolkit/shaders/nature_shadow.fs");
        if (!s_natureShadowShader.id || !s_natureShadowShader.locs || s_natureShadowShader.id == rlGetShaderIdDefault())
            return (Shader){0};
        s_natureShadowShader.locs[SHADER_LOC_VERTEX_POSITION] =
            GetShaderLocationAttrib(s_natureShadowShader, "vertexPosition");
        s_natureShadowShader.locs[SHADER_LOC_VERTEX_TEXCOORD01] =
            GetShaderLocationAttrib(s_natureShadowShader, "vertexTexCoord");
        s_natureShadowShader.locs[SHADER_LOC_VERTEX_TEXCOORD02] =
            GetShaderLocationAttrib(s_natureShadowShader, "vertexTexCoord2");
        s_natureShadowShader.locs[SHADER_LOC_MATRIX_MVP] =
            GetShaderLocation(s_natureShadowShader, "mvp");
        s_natureShadowShader.locs[SHADER_LOC_MATRIX_MODEL] =
            GetShaderLocation(s_natureShadowShader, "matModel");
        s_natureShadowShader.locs[SHADER_LOC_MAP_DIFFUSE] =
            GetShaderLocation(s_natureShadowShader, "texture0");
        (void)Nature_GetCachedLocs(s_natureShadowShader);
        s_natureShadowShaderReady = true;
    }
    return s_natureShadowShader;
}

static Shader Water_GetShader(void)
{
    if (!s_waterShaderReady || s_waterShader.id == 0)
    {
        s_waterShader = ResourceManager_LoadShader("maps/toolkit/shaders/water_surface.vs",
                                                   "maps/toolkit/shaders/water_surface.fs");
        if (!s_waterShader.id || !s_waterShader.locs || s_waterShader.id == rlGetShaderIdDefault())
            return (Shader){0};
        s_waterShader.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(s_waterShader, "vertexPosition");
        s_waterShader.locs[SHADER_LOC_VERTEX_TEXCOORD01] = GetShaderLocationAttrib(s_waterShader, "vertexTexCoord");
        s_waterShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s_waterShader, "mvp");
        s_waterShader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(s_waterShader, "matModel");
        s_waterShader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s_waterShader, "colDiffuse");
        s_waterShader.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(s_waterShader, "texture0");

        s_waterLocTime = GetShaderLocation(s_waterShader, "u_time");
        s_waterLocWaveHeight = GetShaderLocation(s_waterShader, "u_waveHeight");
        s_waterLocWaveScale = GetShaderLocation(s_waterShader, "u_waveScale");
        s_waterLocWaveSpeed = GetShaderLocation(s_waterShader, "u_waveSpeed");
        s_waterLocDetailScale = GetShaderLocation(s_waterShader, "u_detailScale");
        s_waterLocDetailStrength = GetShaderLocation(s_waterShader, "u_detailStrength");
        s_waterLocFlowVelocity = GetShaderLocation(s_waterShader, "u_flowVelocity");
        s_waterLocWaterShape = GetShaderLocation(s_waterShader, "u_waterShape");
        s_waterLocOceanMode = GetShaderLocation(s_waterShader, "u_oceanMode");
        s_waterLocSurfStrength = GetShaderLocation(s_waterShader, "u_surfStrength");
        s_waterLocShoreFieldIsSdf = GetShaderLocation(s_waterShader, "u_shoreFieldIsSdf");
        s_waterLocHorizonFade = GetShaderLocation(s_waterShader, "u_horizonFade");
        s_waterLocMinAlpha = GetShaderLocation(s_waterShader, "u_minAlpha");
        s_waterLocOpacityScale = GetShaderLocation(s_waterShader, "u_opacityScale");
        s_waterLocReflectScale = GetShaderLocation(s_waterShader, "u_reflectScale");
        s_waterLocUniformDepth = GetShaderLocation(s_waterShader, "u_uniformDepth");
        s_waterLocReflectionUV = GetShaderLocation(s_waterShader, "u_reflectionUV");
        s_waterLocBankReflect = GetShaderLocation(s_waterShader, "u_bankReflect");
        s_waterLocLightDir = GetShaderLocation(s_waterShader, "u_lightDir");
        s_waterLocLightColor = GetShaderLocation(s_waterShader, "u_lightColor");
        s_waterLocAmbientColor = GetShaderLocation(s_waterShader, "u_ambientColor");
        s_waterLocHazeColor = GetShaderLocation(s_waterShader, "u_hazeColor");
        s_waterLocNightFactor = GetShaderLocation(s_waterShader, "u_nightFactor");
        s_waterLocViewPos = GetShaderLocation(s_waterShader, "u_viewPos");
        s_waterLocMaxDepth = GetShaderLocation(s_waterShader, "u_maxDepth");
        s_waterLocAbsorption = GetShaderLocation(s_waterShader, "u_absorption");
        s_waterLocDeepColor = GetShaderLocation(s_waterShader, "u_deepColor");
        s_waterLocShallowColor = GetShaderLocation(s_waterShader, "u_shallowColor");
        s_waterLocFoamColor = GetShaderLocation(s_waterShader, "u_foamColor");
        s_waterLocScatterColor = GetShaderLocation(s_waterShader, "u_scatterColor");
        s_waterLocScatterCoeff = GetShaderLocation(s_waterShader, "u_scatterCoeff");
        s_waterLocCausticsStrength = GetShaderLocation(s_waterShader, "u_causticsStrength");
        s_waterLocCausticsScale = GetShaderLocation(s_waterShader, "u_causticsScale");
        s_waterLocFoamThreshold = GetShaderLocation(s_waterShader, "u_foamThreshold");
        s_waterLocGfxDebugView = GetShaderLocation(s_waterShader, "u_gfxDebugView");
        s_waterLocGfxDebugFlags = GetShaderLocation(s_waterShader, "u_gfxDebugFlags");
        s_waterLocCausticTex = GetShaderLocation(s_waterShader, "u_causticTex");
        s_waterLocCameraDepthTex = GetShaderLocation(s_waterShader, "u_cameraDepthTex");
        s_waterLocSsrTex = GetShaderLocation(s_waterShader, "u_ssrTex");
        s_waterLocSsrEnabled = GetShaderLocation(s_waterShader, "u_ssrEnabled");
        s_waterLocHasDepthTex = GetShaderLocation(s_waterShader, "u_hasDepthTex");
        s_waterLocModelPos = GetShaderLocation(s_waterShader, "u_modelPos");
        s_waterLocResolution = GetShaderLocation(s_waterShader, "u_resolution");
        s_waterLocInteractor = GetShaderLocation(s_waterShader, "u_waterInteractor");
        s_waterLocVelocity = GetShaderLocation(s_waterShader, "u_waterVelocity");
        s_waterLocRadius = GetShaderLocation(s_waterShader, "u_waterRadius");

        static const char *ringArrayNames[MAX_WATER_RIPPLES] = {
            "u_rippleRings[0]", "u_rippleRings[1]", "u_rippleRings[2]", "u_rippleRings[3]",
            "u_rippleRings[4]", "u_rippleRings[5]", "u_rippleRings[6]", "u_rippleRings[7]"};
        static const char *paramArrayNames[MAX_WATER_RIPPLES] = {
            "u_rippleParams[0]", "u_rippleParams[1]", "u_rippleParams[2]", "u_rippleParams[3]",
            "u_rippleParams[4]", "u_rippleParams[5]", "u_rippleParams[6]", "u_rippleParams[7]"};
        static const char *ringLegacyNames[MAX_WATER_RIPPLES] = {
            "u_rippleRing0", "u_rippleRing1", "u_rippleRing2", "u_rippleRing3",
            "u_rippleRing4", "u_rippleRing5", "u_rippleRing6", "u_rippleRing7"};
        static const char *paramLegacyNames[MAX_WATER_RIPPLES] = {
            "u_rippleParam0", "u_rippleParam1", "u_rippleParam2", "u_rippleParam3",
            "u_rippleParam4", "u_rippleParam5", "u_rippleParam6", "u_rippleParam7"};
        static const char *shadowSpotNames[MAX_WATER_SHADOW_SPOTS] = {
            "u_waterShadowSpots[0]", "u_waterShadowSpots[1]",
            "u_waterShadowSpots[2]", "u_waterShadowSpots[3]"};
        static const char *obstacleNames[] = {
            "u_obstacle0", "u_obstacle1", "u_obstacle2", "u_obstacle3",
            "u_obstacle4", "u_obstacle5", "u_obstacle6", "u_obstacle7",
            "u_obstacle8", "u_obstacle9", "u_obstacle10", "u_obstacle11"};
        // Query base array name as fallback for rlvk SPIR-V reflection (ENGINE_LANDMINES §25)
        s_waterLocRippleRingsArray = GetShaderLocation(s_waterShader, "u_rippleRings[0]");
        if (s_waterLocRippleRingsArray < 0)
            s_waterLocRippleRingsArray = GetShaderLocation(s_waterShader, "u_rippleRings");
        s_waterLocRippleParamsArray = GetShaderLocation(s_waterShader, "u_rippleParams[0]");
        if (s_waterLocRippleParamsArray < 0)
            s_waterLocRippleParamsArray = GetShaderLocation(s_waterShader, "u_rippleParams");
        s_waterLocShadowSpotsArray = GetShaderLocation(s_waterShader, "u_waterShadowSpots[0]");
        if (s_waterLocShadowSpotsArray < 0)
            s_waterLocShadowSpotsArray = GetShaderLocation(s_waterShader, "u_waterShadowSpots");
        for (int i = 0; i < MAX_WATER_SHADOW_SPOTS; i++)
            s_waterLocShadowSpots[i] = GetShaderLocation(s_waterShader, shadowSpotNames[i]);
        for (int i = 0; i < MAX_WATER_RIPPLES; i++)
        {
            s_waterLocRippleRings[i] = GetShaderLocation(s_waterShader, ringArrayNames[i]);
            if (s_waterLocRippleRings[i] < 0)
                s_waterLocRippleRings[i] = GetShaderLocation(s_waterShader, ringLegacyNames[i]);
            s_waterLocRippleParams[i] = GetShaderLocation(s_waterShader, paramArrayNames[i]);
            if (s_waterLocRippleParams[i] < 0)
                s_waterLocRippleParams[i] = GetShaderLocation(s_waterShader, paramLegacyNames[i]);
        }
        for (int i = 0; i < MAX_WATER_OBSTACLES; i++)
            s_waterLocObstacles[i] = GetShaderLocation(s_waterShader, obstacleNames[i]);
        s_waterLocWaveFieldTex = GetShaderLocation(s_waterShader, "u_waveFieldTex");
        s_waterLocWaveFieldEnabled = GetShaderLocation(s_waterShader, "u_waveFieldEnabled");
        s_waterLocSweBounds = GetShaderLocation(s_waterShader, "u_sweBounds");
        s_waterLocLakeRadii = GetShaderLocation(s_waterShader, "u_lakeRadii");
        s_waterLocLakeSeed = GetShaderLocation(s_waterShader, "u_lakeSeed");
        s_waterLocFlowFieldTex = GetShaderLocation(s_waterShader, "u_flowFieldTex");
        s_waterLocFlowFieldEnabled = GetShaderLocation(s_waterShader, "u_flowFieldEnabled");
        s_waterLocRain = GetShaderLocation(s_waterShader, "u_rain");
        s_waterLocRainRise = GetShaderLocation(s_waterShader, "u_rainRise");
        s_waterLocWaveNormalTex = GetShaderLocation(s_waterShader, "u_waveNormalTex");

        s_waterShadowLocs.locShadowMap = GetShaderLocation(s_waterShader, "shadowMap");
        s_waterShadowLocs.locStaticShadowMap = GetShaderLocation(s_waterShader, "staticShadowMap");
        s_waterShadowLocs.locShadowEnabled = GetShaderLocation(s_waterShader, "u_shadowEnabled");
        s_waterShadowLocs.locShadowFilterQuality = GetShaderLocation(s_waterShader, "u_shadowFilterQuality");
        s_waterShadowLocs.locShadowThinFeatureBoost = GetShaderLocation(s_waterShader, "u_shadowThinFeatureBoost");
        s_waterShadowLocs.locStaticShadowEnabled = GetShaderLocation(s_waterShader, "u_staticShadowEnabled");
        s_waterShadowLocs.locLightVP = GetShaderLocation(s_waterShader, "u_lightVP");
        s_waterShadowLocs.locShadowTexel = GetShaderLocation(s_waterShader, "u_shadowTexel");
        s_waterShadowLocs.locStaticLightVP = GetShaderLocation(s_waterShader, "u_staticLightVP");
        s_waterShadowLocs.locStaticShadowTexel = GetShaderLocation(s_waterShader, "u_staticShadowTexel");
        s_waterShadowLocs.locShadowMetrics = GetShaderLocation(s_waterShader, "u_shadowMetrics");
        s_waterShadowLocs.locMeadowShadowFade = GetShaderLocation(s_waterShader, "u_meadowShadowFade");

        BeginShaderMode(s_waterShader);
        int causticSlot = 1;
        if (s_waterLocCausticTex >= 0)
            SetShaderValue(s_waterShader, s_waterLocCausticTex, &causticSlot, SHADER_UNIFORM_INT);
        int depthSlot = 2;
        if (s_waterLocCameraDepthTex >= 0)
            SetShaderValue(s_waterShader, s_waterLocCameraDepthTex, &depthSlot, SHADER_UNIFORM_INT);
        int waveSlot = 3;
        if (s_waterLocWaveFieldTex >= 0)
            SetShaderValue(s_waterShader, s_waterLocWaveFieldTex, &waveSlot, SHADER_UNIFORM_INT);
        int flowSlot = 4;
        if (s_waterLocFlowFieldTex >= 0)
            SetShaderValue(s_waterShader, s_waterLocFlowFieldTex, &flowSlot, SHADER_UNIFORM_INT);
        int ssrSlot = 5;
        if (s_waterLocSsrTex >= 0)
            SetShaderValue(s_waterShader, s_waterLocSsrTex, &ssrSlot, SHADER_UNIFORM_INT);
        int dynShadowSlot = 6;
        if (s_waterShadowLocs.locShadowMap >= 0)
            SetShaderValue(s_waterShader, s_waterShadowLocs.locShadowMap, &dynShadowSlot, SHADER_UNIFORM_INT);
        int statShadowSlot = 7;
        if (s_waterShadowLocs.locStaticShadowMap >= 0)
            SetShaderValue(s_waterShader, s_waterShadowLocs.locStaticShadowMap, &statShadowSlot, SHADER_UNIFORM_INT);
        int waveNormSlot = 8;
        if (s_waterLocWaveNormalTex >= 0)
            SetShaderValue(s_waterShader, s_waterLocWaveNormalTex, &waveNormSlot, SHADER_UNIFORM_INT);
        EndShaderMode();

        VFXLight_RegisterShader(s_waterShader);
        s_waterShaderReady = true;
    }
    return s_waterShader;
}

static Shader Water_GetBedShader(void)
{
    if (!s_waterBedShaderReady || s_waterBedShader.id == 0)
    {
        s_waterBedShader = ResourceManager_LoadShader("maps/toolkit/shaders/water_bed.vs",
                                                      "maps/toolkit/shaders/water_bed.fs");
        if (!s_waterBedShader.id || !s_waterBedShader.locs || s_waterBedShader.id == rlGetShaderIdDefault())
            return (Shader){0};
        s_waterBedShader.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(s_waterBedShader, "vertexPosition");
        s_waterBedShader.locs[SHADER_LOC_VERTEX_TEXCOORD01] = GetShaderLocationAttrib(s_waterBedShader, "vertexTexCoord");
        s_waterBedShader.locs[SHADER_LOC_VERTEX_NORMAL] = GetShaderLocationAttrib(s_waterBedShader, "vertexNormal");
        s_waterBedShader.locs[SHADER_LOC_VERTEX_COLOR] = GetShaderLocationAttrib(s_waterBedShader, "vertexColor");
        s_waterBedShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(s_waterBedShader, "mvp");
        s_waterBedShader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(s_waterBedShader, "matModel");
        s_waterBedShader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s_waterBedShader, "colDiffuse");
        s_waterBedShader.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(s_waterBedShader, "texture0");

        s_bedLocTime = GetShaderLocation(s_waterBedShader, "u_time");
        s_bedLocWaterHeight = GetShaderLocation(s_waterBedShader, "u_waterHeight");
        s_bedLocLightDir = GetShaderLocation(s_waterBedShader, "u_lightDir");
        s_bedLocLightColor = GetShaderLocation(s_waterBedShader, "u_lightColor");
        s_bedLocAmbientColor = GetShaderLocation(s_waterBedShader, "u_ambientColor");
        s_bedLocViewPos = GetShaderLocation(s_waterBedShader, "u_viewPos");
        s_bedLocCausticsStrength = GetShaderLocation(s_waterBedShader, "u_causticsStrength");
        s_bedLocCausticsScale = GetShaderLocation(s_waterBedShader, "u_causticsScale");
        s_bedLocAbsorption = GetShaderLocation(s_waterBedShader, "u_absorption");
        s_bedLocDeepColor = GetShaderLocation(s_waterBedShader, "u_deepColor");
        s_bedLocShallowColor = GetShaderLocation(s_waterBedShader, "u_shallowColor");
        s_bedLocCausticTex = GetShaderLocation(s_waterBedShader, "u_causticTex");
        s_bedLocWaveFieldTex = GetShaderLocation(s_waterBedShader, "u_waveFieldTex");
        s_bedLocWaveBounds = GetShaderLocation(s_waterBedShader, "u_bedWaveBounds");
        s_bedLocRefraction = GetShaderLocation(s_waterBedShader, "u_refractionStrength");
        s_bedLocModelPos = GetShaderLocation(s_waterBedShader, "u_modelPos");

        s_bedShadowLocs.locShadowMap = GetShaderLocation(s_waterBedShader, "shadowMap");
        s_bedShadowLocs.locStaticShadowMap = GetShaderLocation(s_waterBedShader, "staticShadowMap");
        s_bedShadowLocs.locShadowEnabled = GetShaderLocation(s_waterBedShader, "u_shadowEnabled");
        s_bedShadowLocs.locShadowFilterQuality = GetShaderLocation(s_waterBedShader, "u_shadowFilterQuality");
        s_bedShadowLocs.locShadowThinFeatureBoost = GetShaderLocation(s_waterBedShader, "u_shadowThinFeatureBoost");
        s_bedShadowLocs.locStaticShadowEnabled = GetShaderLocation(s_waterBedShader, "u_staticShadowEnabled");
        s_bedShadowLocs.locLightVP = GetShaderLocation(s_waterBedShader, "u_lightVP");
        s_bedShadowLocs.locShadowTexel = GetShaderLocation(s_waterBedShader, "u_shadowTexel");
        s_bedShadowLocs.locStaticLightVP = GetShaderLocation(s_waterBedShader, "u_staticLightVP");
        s_bedShadowLocs.locStaticShadowTexel = GetShaderLocation(s_waterBedShader, "u_staticShadowTexel");
        s_bedShadowLocs.locShadowMetrics = GetShaderLocation(s_waterBedShader, "u_shadowMetrics");
        s_bedShadowLocs.locMeadowShadowFade = GetShaderLocation(s_waterBedShader, "u_meadowShadowFade");

        BeginShaderMode(s_waterBedShader);
        int causticSlot = 1;
        if (s_bedLocCausticTex >= 0)
            SetShaderValue(s_waterBedShader, s_bedLocCausticTex, &causticSlot, SHADER_UNIFORM_INT);
        int bedWaveSlot = 4;
        if (s_bedLocWaveFieldTex >= 0)
            SetShaderValue(s_waterBedShader, s_bedLocWaveFieldTex, &bedWaveSlot, SHADER_UNIFORM_INT);
        int bedDynShadowSlot = 2;
        if (s_bedShadowLocs.locShadowMap >= 0)
            SetShaderValue(s_waterBedShader, s_bedShadowLocs.locShadowMap, &bedDynShadowSlot, SHADER_UNIFORM_INT);
        int bedStatShadowSlot = 3;
        if (s_bedShadowLocs.locStaticShadowMap >= 0)
            SetShaderValue(s_waterBedShader, s_bedShadowLocs.locStaticShadowMap, &bedStatShadowSlot, SHADER_UNIFORM_INT);
        EndShaderMode();
        s_waterBedShaderReady = true;
    }
    return s_waterBedShader;
}

static Shader FlowerShadow_GetShader(void)
{
    if (!s_flowerShadowShaderReady || s_flowerShadowShader.id == 0)
    {
        s_flowerShadowShader = ResourceManager_LoadShader(
            "maps/toolkit/shaders/flower_shadow.vs",
            "maps/toolkit/shaders/flower_shadow.fs");
        if (!s_flowerShadowShader.id || !s_flowerShadowShader.locs || s_flowerShadowShader.id == rlGetShaderIdDefault())
            return (Shader){0};
        s_flowerShadowShader.locs[SHADER_LOC_VERTEX_POSITION] =
            GetShaderLocationAttrib(s_flowerShadowShader, "vertexPosition");
        s_flowerShadowShader.locs[SHADER_LOC_VERTEX_TEXCOORD01] =
            GetShaderLocationAttrib(s_flowerShadowShader, "vertexTexCoord");
        s_flowerShadowShader.locs[SHADER_LOC_VERTEX_NORMAL] =
            GetShaderLocationAttrib(s_flowerShadowShader, "vertexNormal");
        s_flowerShadowShader.locs[SHADER_LOC_VERTEX_COLOR] =
            GetShaderLocationAttrib(s_flowerShadowShader, "vertexColor");
        s_flowerShadowShader.locs[SHADER_LOC_MATRIX_MVP] =
            GetShaderLocation(s_flowerShadowShader, "mvp");
        s_flowerShadowShader.locs[SHADER_LOC_MATRIX_MODEL] =
            GetShaderLocation(s_flowerShadowShader, "matModel");
        (void)Nature_GetCachedLocs(s_flowerShadowShader);
        s_flowerShadowShaderReady = true;
    }
    return s_flowerShadowShader;
}

static void Nature_UpdateProjectedShadowShader(Shader shader, bool realShadowActive)
{
    static unsigned int s_lastProjectedShadowShaderId = 0;
    static bool s_lastRealShadowActive = false;
    if (shader.id == 0)
        return;
    if (s_lastProjectedShadowFrameId == s_natureRenderFrameId &&
        s_lastProjectedShadowShaderId == shader.id &&
        s_lastRealShadowActive == realShadowActive)
        return;

    s_lastProjectedShadowFrameId = s_natureRenderFrameId;
    s_lastProjectedShadowShaderId = shader.id;
    s_lastRealShadowActive = realShadowActive;

    const NatureShaderLocs *locs = Nature_GetCachedLocs(shader);
    const Vector3 lightTravel = Environment_GetSunDirection();
    const Vector4 shadowColor = ColorNormalize(Environment_GetShadowColor());
    const Vector3 shadowTint = {
        fminf(1.0f, shadowColor.x * 0.74f),
        fminf(1.0f, shadowColor.y * 0.76f),
        fminf(1.0f, shadowColor.z * 0.78f),
    };

    const float projectionScale = realShadowActive ? 0.44f : 0.62f;
    const float widthScale = realShadowActive ? 1.32f : 1.24f;
    const float tipWidth = realShadowActive ? 0.88f : 0.80f;
    const float shadowStrength = realShadowActive ? 0.68f : 0.78f;

    if (locs->lightTravel >= 0)
        SetShaderValue(shader, locs->lightTravel, &lightTravel, SHADER_UNIFORM_VEC3);
    if (locs->shadowTint >= 0)
        SetShaderValue(shader, locs->shadowTint, &shadowTint, SHADER_UNIFORM_VEC3);
    if (locs->projectionScale >= 0)
        SetShaderValue(shader, locs->projectionScale, &projectionScale, SHADER_UNIFORM_FLOAT);
    if (locs->widthScale >= 0)
        SetShaderValue(shader, locs->widthScale, &widthScale, SHADER_UNIFORM_FLOAT);
    if (locs->tipWidth >= 0)
        SetShaderValue(shader, locs->tipWidth, &tipWidth, SHADER_UNIFORM_FLOAT);
    if (locs->shadowStrength >= 0)
        SetShaderValue(shader, locs->shadowStrength, &shadowStrength, SHADER_UNIFORM_FLOAT);
}

// ============================================================================
// GEOMETRY BUILDER PRIMITIVES (Supports both Quads & Zero-Discard 3D Diamonds/Tris)
// ============================================================================
static inline void Nature_SetVertex(Mesh *mesh, int index, Vector3 p, Vector3 n,
                                    float phase, float heightMask, Color color)
{
    const int v3 = index * 3;
    const int v2 = index * 2;
    const int v4 = index * 4;
    mesh->vertices[v3 + 0] = p.x;
    mesh->vertices[v3 + 1] = p.y;
    mesh->vertices[v3 + 2] = p.z;
    mesh->normals[v3 + 0] = n.x;
    mesh->normals[v3 + 1] = n.y;
    mesh->normals[v3 + 2] = n.z;
    mesh->texcoords[v2 + 0] = phase;
    mesh->texcoords[v2 + 1] = heightMask;
    mesh->texcoords2[v2 + 0] = -1.0f;
    mesh->texcoords2[v2 + 1] = heightMask;
    mesh->colors[v4 + 0] = color.r;
    mesh->colors[v4 + 1] = color.g;
    mesh->colors[v4 + 2] = color.b;
    mesh->colors[v4 + 3] = 255;
}

static inline void Nature_SetUv2(Mesh *mesh, int index, float u, float v)
{
    const int v2 = index * 2;
    mesh->texcoords2[v2 + 0] = u;
    mesh->texcoords2[v2 + 1] = v;
}

// Tam giác đơn 3D (Dùng cho ngọn lá cỏ nhọn hoặc cánh hoa LOD1/LOD2 không cần discard)
static inline void Nature_AddTri(Mesh *mesh, int *cursor,
                                 Vector3 p0, Vector3 p1, Vector3 p2, Vector3 normal,
                                 float phase, float h0, float h1, float h2,
                                 Color c0, Color c1, Color c2)
{
    int c = *cursor;
    Nature_SetVertex(mesh, c + 0, p0, normal, phase, h0, c0);
    Nature_SetVertex(mesh, c + 1, p1, normal, phase, h1, c1);
    Nature_SetVertex(mesh, c + 2, p2, normal, phase, h2, c2);
    *cursor = c + 3;
}

// Cánh hoa 3D hình kim cương uốn cong (2 tam giác = 6 đỉnh, đầu nhọn tự nhiên, 0% Overdraw)
static inline void Nature_AddDiamondPetal(Mesh *mesh, int *cursor,
                                          Vector3 pBase, Vector3 pLeft, Vector3 pRight, Vector3 pTip,
                                          Vector3 nLower, Vector3 nUpper,
                                          float phase, float hBase, float hMid, float hTip,
                                          Color cBase, Color cMid, Color cTip)
{
    const int base = *cursor;
    Nature_SetVertex(mesh, base + 0, pBase, nLower, phase, hBase, cBase);
    Nature_SetVertex(mesh, base + 1, pLeft, nLower, phase, hMid, cMid);
    Nature_SetVertex(mesh, base + 2, pRight, nLower, phase, hMid, cMid);
    Nature_SetVertex(mesh, base + 3, pLeft, nUpper, phase, hMid, cMid);
    Nature_SetVertex(mesh, base + 4, pTip, nUpper, phase, hTip, cTip);
    Nature_SetVertex(mesh, base + 5, pRight, nUpper, phase, hMid, cMid);
    Nature_SetUv2(mesh, base + 0, 0.0f, 0.0f);
    Nature_SetUv2(mesh, base + 1, -1.0f, 0.56f);
    Nature_SetUv2(mesh, base + 2, 1.0f, 0.56f);
    Nature_SetUv2(mesh, base + 3, -1.0f, 0.56f);
    Nature_SetUv2(mesh, base + 4, 0.0f, 1.0f);
    Nature_SetUv2(mesh, base + 5, 1.0f, 0.56f);
    *cursor = base + 6;
}

static inline void Nature_AddQuad(Mesh *mesh, int *cursor, Vector3 p0, Vector3 p1,
                                  Vector3 p2, Vector3 p3, Vector3 normal,
                                  float phase, float h0, float h1, Color c0, Color c1)
{
    const int base = *cursor;
    Nature_SetVertex(mesh, base + 0, p0, normal, phase, h0, c0);
    Nature_SetVertex(mesh, base + 1, p1, normal, phase, h0, c0);
    Nature_SetVertex(mesh, base + 2, p2, normal, phase, h1, c1);
    Nature_SetVertex(mesh, base + 3, p0, normal, phase, h0, c0);
    Nature_SetVertex(mesh, base + 4, p2, normal, phase, h1, c1);
    Nature_SetVertex(mesh, base + 5, p3, normal, phase, h1, c1);
    *cursor = base + 6;
}

static inline void Nature_AddTexturedQuad(Mesh *mesh, int *cursor, Vector3 p0, Vector3 p1,
                                          Vector3 p2, Vector3 p3, Vector3 normal,
                                          float phase, float h0, float h1, Color c0, Color c1)
{
    const int base = *cursor;
    Nature_AddQuad(mesh, cursor, p0, p1, p2, p3, normal, phase, h0, h1, c0, c1);
    Nature_SetUv2(mesh, base + 0, 0.0f, h0);
    Nature_SetUv2(mesh, base + 1, 1.0f, h0);
    Nature_SetUv2(mesh, base + 2, 1.0f, h1);
    Nature_SetUv2(mesh, base + 3, 0.0f, h0);
    Nature_SetUv2(mesh, base + 4, 1.0f, h1);
    Nature_SetUv2(mesh, base + 5, 0.0f, h1);
}

static inline void Nature_AddTexturedBloom(Mesh *mesh, int *cursor, Vector3 p0, Vector3 p1,
                                           Vector3 p2, Vector3 p3, Vector3 normal,
                                           float phase, Color color, Vector4 uvRect)
{
    const int base = *cursor;
    Nature_AddQuad(mesh, cursor, p0, p1, p2, p3, normal, phase, 1.0f, 1.0f, color, color);
    Nature_SetUv2(mesh, base + 0, uvRect.x, uvRect.y);
    Nature_SetUv2(mesh, base + 1, uvRect.z, uvRect.y);
    Nature_SetUv2(mesh, base + 2, uvRect.z, uvRect.w);
    Nature_SetUv2(mesh, base + 3, uvRect.x, uvRect.y);
    Nature_SetUv2(mesh, base + 4, uvRect.z, uvRect.w);
    Nature_SetUv2(mesh, base + 5, uvRect.x, uvRect.w);
}

static inline void Nature_AddQuad4(Mesh *mesh, int *cursor, Vector3 p0, Vector3 p1,
                                   Vector3 p2, Vector3 p3, Vector3 normal,
                                   float phase, Color c0, Color c1, Color c2, Color c3)
{
    const int base = *cursor;
    Nature_SetVertex(mesh, base + 0, p0, normal, phase, 0.0f, c0);
    Nature_SetVertex(mesh, base + 1, p1, normal, phase, 0.0f, c1);
    Nature_SetVertex(mesh, base + 2, p2, normal, phase, 0.0f, c2);
    Nature_SetVertex(mesh, base + 3, p0, normal, phase, 0.0f, c0);
    Nature_SetVertex(mesh, base + 4, p2, normal, phase, 0.0f, c2);
    Nature_SetVertex(mesh, base + 5, p3, normal, phase, 0.0f, c3);
    *cursor = base + 6;
}

static Mesh Nature_AllocMesh(int vertexCount)
{
    Mesh mesh = {0};
    if (vertexCount <= 0 || (size_t)vertexCount > INT_MAX / (3u * sizeof(float)))
        return mesh;
    mesh.vertexCount = vertexCount;
    mesh.triangleCount = vertexCount / 3;
    mesh.vertices = (float *)MemAlloc((unsigned int)vertexCount * 3u * sizeof(float));
    mesh.normals = (float *)MemAlloc((unsigned int)vertexCount * 3u * sizeof(float));
    mesh.texcoords = (float *)MemAlloc((unsigned int)vertexCount * 2u * sizeof(float));
    mesh.texcoords2 = (float *)MemAlloc((unsigned int)vertexCount * 2u * sizeof(float));
    mesh.colors = (unsigned char *)MemAlloc((unsigned int)vertexCount * 4u * sizeof(unsigned char));
    if (!mesh.vertices || !mesh.normals || !mesh.texcoords || !mesh.texcoords2 || !mesh.colors)
    {
        if (mesh.vertices)
            MemFree(mesh.vertices);
        if (mesh.normals)
            MemFree(mesh.normals);
        if (mesh.texcoords)
            MemFree(mesh.texcoords);
        if (mesh.texcoords2)
            MemFree(mesh.texcoords2);
        if (mesh.colors)
            MemFree(mesh.colors);
        return (Mesh){0};
    }
    return mesh;
}

static Model Nature_ModelFromMesh(Mesh mesh, Shader shader)
{
    if (mesh.vertexCount <= 0 || !mesh.vertices)
        return (Model){0};
    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    if (model.materialCount > 0 && model.materials)
    {
        model.materials[0].shader = shader;
        // Only attach shadow maps to shaders configured with MapShadow_ConfigureShader;
        // otherwise MATERIAL_MAP_OCCLUSION (slot 4) clobbers custom samplers like u_flowFieldTex.
        if (shader.locs != NULL &&
            (shader.locs[SHADER_LOC_MAP_OCCLUSION] >= 0 ||
             shader.locs[SHADER_LOC_MAP_HEIGHT] >= 0))
            MapShadow_AttachMaterial(&model.materials[0]);
    }
    return model;
}

// Mesh materials capture borrowed shadow IDs at build time. Reattach at
// draw time so a map survives a resize or a graphics-quality transition.
static void Nature_DrawReceiverModel(const Model *model, Shader shader, Matrix transform)
{
    if (!model || !model->meshes || !model->materials || !model->meshMaterial ||
        !shader.id || !shader.locs || shader.id == rlGetShaderIdDefault()) return;
    const bool shadows = shader.locs[SHADER_LOC_MAP_OCCLUSION] >= 0 ||
                         shader.locs[SHADER_LOC_MAP_HEIGHT] >= 0;
    for (int i = 0; i < model->meshCount; ++i)
    {
        const int slot = model->meshMaterial[i];
        if (slot < 0 || slot >= model->materialCount) continue;
        Material mat = model->materials[slot];
        if (!mat.maps) continue;
        mat.shader = shader;
        if (shadows) MapShadow_AttachMaterial(&mat);
        DrawMesh(model->meshes[i], mat, transform);
    }
}

typedef enum NatureWindResponseKind
{
    NATURE_WIND_RESPONSE_GRASS = 0,
    NATURE_WIND_RESPONSE_FLOWER,
    NATURE_WIND_RESPONSE_STATIC,
} NatureWindResponseKind;

static inline Vector4 Nature_GetWindResponse(NatureWindResponseKind kind)
{
    if (kind == NATURE_WIND_RESPONSE_FLOWER)
        return (Vector4){0.09f, 0.24f, 3.6f, 0.92f};
    if (kind == NATURE_WIND_RESPONSE_STATIC)
        return (Vector4){0.0f, 0.0f, 0.0f, 0.0f};
    return (Vector4){0.035f, 0.28f, 5.8f, 1.18f};
}

static inline bool Nature_IsIdentityMatrix(Matrix m)
{
    // Test translation first so camera/world transforms short-circuit on the first compare
    return (m.m12 == 0.0f && m.m13 == 0.0f && m.m14 == 0.0f &&
            m.m0 == 1.0f && m.m5 == 1.0f && m.m10 == 1.0f && m.m15 == 1.0f &&
            m.m1 == 0.0f && m.m2 == 0.0f && m.m3 == 0.0f &&
            m.m4 == 0.0f && m.m6 == 0.0f && m.m7 == 0.0f &&
            m.m8 == 0.0f && m.m9 == 0.0f && m.m11 == 0.0f);
}

static inline Matrix Nature_FastInvertTransform(Matrix m)
{
    if (Nature_IsIdentityMatrix(m))
        return m;
    return MatrixInvert(m);
}

static inline void Nature_UploadStaticConstantsOnce(Shader shader, NatureShaderLocs *locs)
{
    if (locs->staticConstantsUploaded)
        return;
    if (locs->interactionWorldSize >= 0)
        SetShaderValue(shader, locs->interactionWorldSize, &kNatureInteractionWorldSize, SHADER_UNIFORM_FLOAT);
    if (locs->interactionMaxBend >= 0)
        SetShaderValue(shader, locs->interactionMaxBend, &kNatureInteractionMaxBend, SHADER_UNIFORM_FLOAT);
    locs->staticConstantsUploaded = true;
}

static void Nature_UpdateWindFieldShader(Shader shader, NatureShaderLocs *locs,
                                         Vector2 fallbackDirection,
                                         NatureWindResponseKind responseKind,
                                         float compliance, bool firstUploadThisFrame)
{
    WindMacroConfig macro = s_natureWindMacro;
    const int cacheEnabled = (s_natureMacroReady && s_natureWindReceiverReady &&
                              responseKind == NATURE_WIND_RESPONSE_GRASS && compliance <= 0.12f)
                                 ? 1
                                 : 0;
    if (firstUploadThisFrame || locs->lastWindCacheEnabled != cacheEnabled)
    {
        if (locs->windCacheEnabled >= 0)
            SetShaderValue(shader, locs->windCacheEnabled, &cacheEnabled, SHADER_UNIFORM_INT);
        if (cacheEnabled)
        {
            if (locs->windCacheRegion >= 0)
                SetShaderValue(shader, locs->windCacheRegion, &s_natureMacroRegion, SHADER_UNIFORM_VEC4);
            if (locs->windCacheScale >= 0)
                SetShaderValue(shader, locs->windCacheScale, &s_natureMacroScale, SHADER_UNIFORM_FLOAT);
            if (locs->windCacheTimeRange >= 0)
                SetShaderValue(shader, locs->windCacheTimeRange, &s_natureMacroTimeRange, SHADER_UNIFORM_VEC2);
            if (!s_natureInstancePass && locs->windCacheMap >= 0)
                SetShaderValueTexture(shader, locs->windCacheMap, s_natureMacroTexture);
        }
        locs->lastWindCacheEnabled = cacheEnabled;
    }

    if (firstUploadThisFrame || (!s_natureWindReceiverReady &&
        (fallbackDirection.x != locs->lastFallbackDirection.x ||
         fallbackDirection.y != locs->lastFallbackDirection.y)))
    {
        locs->lastFallbackDirection = fallbackDirection;
        if (!s_natureWindReceiverReady)
        {
            const float directionLength = sqrtf(fallbackDirection.x * fallbackDirection.x +
                                                fallbackDirection.y * fallbackDirection.y);
            const Vector2 direction = (directionLength > 0.0001f)
                                          ? (Vector2){fallbackDirection.x / directionLength,
                                                      fallbackDirection.y / directionLength}
                                          : (Vector2){0.0f, 0.0f};
            macro = (WindMacroConfig){
                .baseDirection = {direction.x * kNatureWindReferenceSpeed, 0.0f,
                                  direction.y * kNatureWindReferenceSpeed},
                .gustAmplitude = 0.6f,
                .noiseScale = 0.06f,
                .noiseSpeed = 1.0f,
                .terrainLiftK = 0.0f,
            };
        }
        if (locs->windBaseVelocity >= 0)
            SetShaderValue(shader, locs->windBaseVelocity, &macro.baseDirection, SHADER_UNIFORM_VEC3);
        if (locs->windGustAmplitude >= 0)
            SetShaderValue(shader, locs->windGustAmplitude, &macro.gustAmplitude, SHADER_UNIFORM_FLOAT);
        if (locs->windNoiseScale >= 0)
            SetShaderValue(shader, locs->windNoiseScale, &macro.noiseScale, SHADER_UNIFORM_FLOAT);
        if (locs->windNoiseSpeed >= 0)
            SetShaderValue(shader, locs->windNoiseSpeed, &macro.noiseSpeed, SHADER_UNIFORM_FLOAT);
        int fieldDetail = (GfxQuality_Get() >= GFX_MED) ? 1 : 0;
        if (locs->windFieldDetail >= 0)
            SetShaderValue(shader, locs->windFieldDetail, &fieldDetail, SHADER_UNIFORM_INT);
    }

    if (firstUploadThisFrame || locs->lastResponseKind != (int)responseKind)
    {
        const Vector4 response = Nature_GetWindResponse(responseKind);
        if (locs->natureWindResponse >= 0)
            SetShaderValue(shader, locs->natureWindResponse, &response, SHADER_UNIFORM_VEC4);
        locs->lastResponseKind = (int)responseKind;
    }
}

static void Nature_UpdateShader(Shader shader, float time, Vector2 windDirection, float windStrength,
                                bool useTexture, float alphaCutoff,
                                NatureWindResponseKind responseKind)
{
    if (shader.id == 0)
        return;

    NatureShaderLocs *locs = Nature_GetCachedLocsMutable(shader);
    Nature_UploadStaticConstantsOnce(shader, locs);
    const bool firstUploadThisFrame = (locs->lastVisibleFrameId != s_natureRenderFrameId);

    if (locs->worldFromShaderSpace >= 0)
    {
        const Matrix curTransform = rlGetMatrixTransform();
        const bool isIdentity = Nature_IsIdentityMatrix(curTransform);
        if (firstUploadThisFrame || !isIdentity || !locs->lastWorldWasIdentity)
        {
            const Matrix worldFromShaderSpace = isIdentity ? curTransform : MatrixInvert(curTransform);
            SetShaderValueMatrix(shader, locs->worldFromShaderSpace, worldFromShaderSpace);
            locs->lastWorldWasIdentity = isIdentity;
        }
    }

    if (GfxDebug_Get()->freezeWind)
    {
        time = 0.0f;
        windStrength = 0.0f;
    }

    // Several flora systems or cameras may share one shader in a frame.
    if (locs->time >= 0 && (firstUploadThisFrame || locs->lastTime != time))
    {
        SetShaderValue(shader, locs->time, &time, SHADER_UNIFORM_FLOAT);
        locs->lastTime = time;
    }
    if (locs->viewPos >= 0 && (firstUploadThisFrame ||
        locs->lastViewPos.x != camera.position.x || locs->lastViewPos.y != camera.position.y ||
        locs->lastViewPos.z != camera.position.z))
    {
        SetShaderValue(shader, locs->viewPos, &camera.position, SHADER_UNIFORM_VEC3);
        locs->lastViewPos = camera.position;
    }
    if (firstUploadThisFrame)
    {
        locs->lastVisibleFrameId = s_natureRenderFrameId;

        if (locs->gfxDebugView >= 0)
        {
            int dv = (int)GfxDebug_GetView();
            SetShaderValue(shader, locs->gfxDebugView, &dv, SHADER_UNIFORM_INT);
        }
        if (locs->gfxDebugFlags >= 0)
        {
            int df = (int)GfxDebug_GetShaderFlags();
            SetShaderValue(shader, locs->gfxDebugFlags, &df, SHADER_UNIFORM_INT);
        }

        Environment_BindCloudShadowShader(shader);

        const Vector3 lightDir = Vector3Negate(Environment_GetSunDirection());
        const Vector4 sun = ColorNormalize(Environment_GetSunColor());
        const Vector4 ambient = ColorNormalize(Environment_GetAmbientColor());
        const float sunIntensity = Environment_GetSunIntensity();
        const Vector3 sunRgb = Vector3Scale((Vector3){sun.x, sun.y, sun.z}, sunIntensity);
        const float ambientFill = 1.0f + fminf(sunIntensity * 0.08f, 0.14f);
        const Vector3 ambientRgb = {
            fminf(ambient.x * ambientFill + 0.015f, 1.0f),
            fminf(ambient.y * ambientFill + 0.022f, 1.0f),
            fminf(ambient.z * ambientFill + 0.012f, 1.0f),
        };

        if (locs->lightDir >= 0)
            SetShaderValue(shader, locs->lightDir, &lightDir, SHADER_UNIFORM_VEC3);
        if (locs->lightColor >= 0)
            SetShaderValue(shader, locs->lightColor, &sunRgb, SHADER_UNIFORM_VEC3);
        if (locs->ambientColor >= 0)
            SetShaderValue(shader, locs->ambientColor, &ambientRgb, SHADER_UNIFORM_VEC3);
        if (locs->groundBounceTint >= 0)
        {
            const Vector3 tint = Environment_GetGroundBounceTint();
            SetShaderValue(shader, locs->groundBounceTint, &tint, SHADER_UNIFORM_VEC3);
        }
        if (locs->aerialHaze >= 0)
        {
            const EnvFogConfig fog = Environment_GetFogConfig();
            const float hazeScale = (!AtmosphereLUT_IsAerialPassActive() && fog.enabled && fog.density > 0.0001f) ? 0.83f : 0.0f;
            const Vector4 haze = {
                (fog.color.r / 255.0f) * 0.70f,
                (fog.color.g / 255.0f) * 0.70f,
                (fog.color.b / 255.0f) * 0.70f,
                hazeScale,
            };
            SetShaderValue(shader, locs->aerialHaze, &haze, SHADER_UNIFORM_VEC4);
        }

        if (locs->sssParams >= 0)
        {
            const Vector4 sss = (GfxQuality_Get() >= GFX_MED)
                                    ? (Vector4){1.45f, 0.34f, 0.78f, 0.85f}
                                    : (Vector4){0.85f, 0.24f, 0.45f, 0.55f};
            SetShaderValue(shader, locs->sssParams, &sss, SHADER_UNIFORM_VEC4);
        }

        Vector4 seismicOriginDir = {0}, seismicParams = {0}, seismicProfile = {0};
        MapManager_GetGroundWaveParams(&seismicOriginDir, &seismicParams, &seismicProfile);
        if (locs->seismicOriginDir >= 0)
            SetShaderValue(shader, locs->seismicOriginDir, &seismicOriginDir, SHADER_UNIFORM_VEC4);
        if (locs->seismicParams >= 0)
            SetShaderValue(shader, locs->seismicParams, &seismicParams, SHADER_UNIFORM_VEC4);
        if (locs->seismicProfile >= 0)
            SetShaderValue(shader, locs->seismicProfile, &seismicProfile, SHADER_UNIFORM_VEC4);

        int interactionEnabled = s_natureInteractionReady ? 1 : 0;
        if (locs->interactionEnabled >= 0)
            SetShaderValue(shader, locs->interactionEnabled, &interactionEnabled, SHADER_UNIFORM_INT);
        if (interactionEnabled)
        {
            if (locs->interactionCenter >= 0)
                SetShaderValue(shader, locs->interactionCenter, &s_natureInteractionCenter, SHADER_UNIFORM_VEC2);
            if (!s_natureInstancePass && locs->interactionMap >= 0)
                SetShaderValueTexture(shader, locs->interactionMap, s_natureInteractionTexture);
        }

        int windImpactEnabled = s_natureWindImpactEnabled ? 1 : 0;
        if (locs->windImpactEnabled >= 0)
            SetShaderValue(shader, locs->windImpactEnabled, &windImpactEnabled, SHADER_UNIFORM_INT);
        if (windImpactEnabled)
        {
            if (locs->windImpactCenter >= 0)
                SetShaderValue(shader, locs->windImpactCenter, &s_natureWindImpactCenter, SHADER_UNIFORM_VEC2);
            if (locs->windImpactDirection >= 0)
                SetShaderValue(shader, locs->windImpactDirection, &s_natureWindImpactDirection, SHADER_UNIFORM_VEC2);
            if (locs->windImpactType >= 0)
                SetShaderValue(shader, locs->windImpactType, &s_natureWindImpactType, SHADER_UNIFORM_INT);
            if (locs->windImpactRadius >= 0)
                SetShaderValue(shader, locs->windImpactRadius, &s_natureWindImpactRadius, SHADER_UNIFORM_FLOAT);
            if (locs->windImpactStrength >= 0)
                SetShaderValue(shader, locs->windImpactStrength, &s_natureWindImpactStrength, SHADER_UNIFORM_FLOAT);
            if (locs->windImpactAge >= 0)
                SetShaderValue(shader, locs->windImpactAge, &s_natureWindImpactAge, SHADER_UNIFORM_FLOAT);

            if (Nature_WindTraceEnabled() && !s_natureWindTraceVisibleUploaded)
            {
                const bool uniformsValid = (locs->worldFromShaderSpace >= 0 || locs->worldOffset >= 0) &&
                                           locs->windImpactEnabled >= 0 && locs->windImpactCenter >= 0 &&
                                           locs->windImpactDirection >= 0 && locs->windImpactType >= 0 &&
                                           locs->windImpactRadius >= 0 &&
                                           locs->windImpactStrength >= 0 && locs->windImpactAge >= 0;
                TraceLog(uniformsValid ? LOG_INFO : LOG_WARNING,
                         "[WIND_TRACE] vegetation_shader pass=visible shader=%u uniforms=%s enabled=%d type=%d center=(%.2f,%.2f) radius=%.2f bend=%.3f age=%.3f",
                         shader.id, uniformsValid ? "ok" : "MISSING", windImpactEnabled,
                         s_natureWindImpactType,
                         s_natureWindImpactCenter.x, s_natureWindImpactCenter.y,
                         s_natureWindImpactRadius, s_natureWindImpactStrength,
                         s_natureWindImpactAge);
                s_natureWindTraceVisibleUploaded = true;
            }
        }

        if (locs->shadowMap >= 0 || locs->staticShadowMap >= 0)
            MapShadow_UpdateWorldShader(shader);
    }

    // Version-stamped: zero GPU upload when unchanged across frames, instant update if changed mid-frame
    Nature_UploadGrassStateUniforms(shader);

    if (firstUploadThisFrame || fabsf(locs->lastWindStrength - windStrength) > 0.0001f)
    {
        if (locs->windStrength >= 0)
            SetShaderValue(shader, locs->windStrength, &windStrength, SHADER_UNIFORM_FLOAT);
        locs->lastWindStrength = windStrength;
    }

    Nature_UpdateWindFieldShader(shader, locs, windDirection, responseKind, windStrength, firstUploadThisFrame);
    Nature_BindInstanceReceivers(shader, locs, false);

    int textured = useTexture ? 1 : 0;
    if (firstUploadThisFrame || locs->lastUseTexture != textured)
    {
        if (locs->useTexture >= 0)
            SetShaderValue(shader, locs->useTexture, &textured, SHADER_UNIFORM_INT);
        float tipSoftening = useTexture ? 0.22f : 0.85f;
        if (locs->grassTipSoftening >= 0)
            SetShaderValue(shader, locs->grassTipSoftening, &tipSoftening, SHADER_UNIFORM_FLOAT);
        locs->lastUseTexture = textured;
    }

    if (firstUploadThisFrame || fabsf(locs->lastAlphaCutoff - alphaCutoff) > 0.0001f)
    {
        if (locs->alphaCutoff >= 0)
            SetShaderValue(shader, locs->alphaCutoff, &alphaCutoff, SHADER_UNIFORM_FLOAT);
        locs->lastAlphaCutoff = alphaCutoff;
    }
}

static void Nature_UpdateShadowShader(Shader shader, float time, Vector2 windDirection,
                                      float windStrength, bool useTexture, float alphaCutoff,
                                      NatureWindResponseKind responseKind)
{
    if (shader.id == 0)
        return;

    NatureShaderLocs *locs = Nature_GetCachedLocsMutable(shader);
    Nature_UploadStaticConstantsOnce(shader, locs);
    const bool firstUploadThisFrame = (locs->lastShadowFrameId != s_natureRenderFrameId);

    if (locs->worldFromShaderSpace >= 0)
    {
        const Matrix curTransform = rlGetMatrixTransform();
        const bool isIdentity = Nature_IsIdentityMatrix(curTransform);
        if (firstUploadThisFrame || !isIdentity || !locs->lastWorldWasIdentity)
        {
            const Matrix worldFromShaderSpace = isIdentity ? curTransform : MatrixInvert(curTransform);
            SetShaderValueMatrix(shader, locs->worldFromShaderSpace, worldFromShaderSpace);
            locs->lastWorldWasIdentity = isIdentity;
        }
    }

    if (GfxDebug_Get()->freezeWind)
    {
        time = 0.0f;
        windStrength = 0.0f;
    }
    if (locs->time >= 0 && (firstUploadThisFrame || locs->lastTime != time))
    {
        SetShaderValue(shader, locs->time, &time, SHADER_UNIFORM_FLOAT);
        locs->lastTime = time;
    }
    if (firstUploadThisFrame)
    {
        locs->lastShadowFrameId = s_natureRenderFrameId;

        Vector4 seismicOriginDir = {0}, seismicParams = {0}, seismicProfile = {0};
        MapManager_GetGroundWaveParams(&seismicOriginDir, &seismicParams, &seismicProfile);
        if (locs->seismicOriginDir >= 0)
            SetShaderValue(shader, locs->seismicOriginDir, &seismicOriginDir, SHADER_UNIFORM_VEC4);
        if (locs->seismicParams >= 0)
            SetShaderValue(shader, locs->seismicParams, &seismicParams, SHADER_UNIFORM_VEC4);
        if (locs->seismicProfile >= 0)
            SetShaderValue(shader, locs->seismicProfile, &seismicProfile, SHADER_UNIFORM_VEC4);

        int interactionEnabled = s_natureInteractionReady ? 1 : 0;
        if (locs->interactionEnabled >= 0)
            SetShaderValue(shader, locs->interactionEnabled, &interactionEnabled, SHADER_UNIFORM_INT);
        if (interactionEnabled)
        {
            if (locs->interactionCenter >= 0)
                SetShaderValue(shader, locs->interactionCenter, &s_natureInteractionCenter, SHADER_UNIFORM_VEC2);
            if (!s_natureInstancePass && locs->interactionMap >= 0)
                SetShaderValueTexture(shader, locs->interactionMap, s_natureInteractionTexture);
        }

        int windImpactEnabled = s_natureWindImpactEnabled ? 1 : 0;
        if (locs->windImpactEnabled >= 0)
            SetShaderValue(shader, locs->windImpactEnabled, &windImpactEnabled, SHADER_UNIFORM_INT);
        if (windImpactEnabled)
        {
            if (locs->windImpactCenter >= 0)
                SetShaderValue(shader, locs->windImpactCenter, &s_natureWindImpactCenter, SHADER_UNIFORM_VEC2);
            if (locs->windImpactDirection >= 0)
                SetShaderValue(shader, locs->windImpactDirection, &s_natureWindImpactDirection, SHADER_UNIFORM_VEC2);
            if (locs->windImpactType >= 0)
                SetShaderValue(shader, locs->windImpactType, &s_natureWindImpactType, SHADER_UNIFORM_INT);
            if (locs->windImpactRadius >= 0)
                SetShaderValue(shader, locs->windImpactRadius, &s_natureWindImpactRadius, SHADER_UNIFORM_FLOAT);
            if (locs->windImpactStrength >= 0)
                SetShaderValue(shader, locs->windImpactStrength, &s_natureWindImpactStrength, SHADER_UNIFORM_FLOAT);
            if (locs->windImpactAge >= 0)
                SetShaderValue(shader, locs->windImpactAge, &s_natureWindImpactAge, SHADER_UNIFORM_FLOAT);

            if (Nature_WindTraceEnabled() && !s_natureWindTraceShadowUploaded)
                s_natureWindTraceShadowUploaded = true;
        }
    }

    Nature_UploadGrassStateUniforms(shader);

    if (firstUploadThisFrame || fabsf(locs->lastWindStrength - windStrength) > 0.0001f)
    {
        if (locs->windStrength >= 0)
            SetShaderValue(shader, locs->windStrength, &windStrength, SHADER_UNIFORM_FLOAT);
        locs->lastWindStrength = windStrength;
    }

    Nature_UpdateWindFieldShader(shader, locs, windDirection, responseKind, windStrength, firstUploadThisFrame);
    Nature_BindInstanceReceivers(shader, locs, true);

    int textured = useTexture ? 1 : 0;
    if (firstUploadThisFrame || locs->lastUseTexture != textured)
    {
        if (locs->useTexture >= 0)
            SetShaderValue(shader, locs->useTexture, &textured, SHADER_UNIFORM_INT);
        float alphaCoverage = useTexture ? 0.75f : 0.0f;
        if (locs->alphaCoverage >= 0)
            SetShaderValue(shader, locs->alphaCoverage, &alphaCoverage, SHADER_UNIFORM_FLOAT);
        locs->lastUseTexture = textured;
    }

    if (firstUploadThisFrame || fabsf(locs->lastAlphaCutoff - alphaCutoff) > 0.0001f)
    {
        if (locs->alphaCutoff >= 0)
            SetShaderValue(shader, locs->alphaCutoff, &alphaCutoff, SHADER_UNIFORM_FLOAT);
        locs->lastAlphaCutoff = alphaCutoff;
    }
}

static bool Nature_UseLegacyCasterPath(void)
{
    static int legacy = -1;
    if (legacy < 0)
    {
        const char *path = getenv("WUXING_VEGETATION_SHADOW_PATH");
        legacy = path && strcmp(path, "legacy") == 0;
    }
    return legacy != 0;
}

static float Nature_CasterSeismicAmplitude(void)
{
    Vector4 params, profile;
    MapManager_GetGroundWaveParams(NULL, &params, &profile);
    return (profile.w > 0.5f && params.z > 0.0001f) ? params.z : 0.0f;
}

// ============================================================================
// DYNAMIC VEGETATION VELOCITY PASS QUEUE (TAA Motion Vectors)
// ============================================================================
#define NATURE_VEL_MAX_MEADOWS 8
#define NATURE_VEL_MAX_COLAU   8
#define NATURE_VEL_TIME_SLOTS  16

typedef struct
{
    MapMeadowSurface *meadow;
    Vector3 worldOffset;
    float time;
    float prevTime;
    Vector2 windDirection;
    float windStrength;
    Vector4 tuftBands;
    Vector2 fadeRange;
    Vector3 camPos;
    bool bandBatched;
    bool compactNow;
} NatureVelMeadowEntry;

typedef struct
{
    MapCoLauField *fields;
    int fieldCount;
    Vector3 worldOffset;
    float time;
    float prevTime;
    Vector2 windDirection;
    float windStrength;
} NatureVelCoLauEntry;

typedef struct
{
    const void *key;
    float lastTime, previousTime;
    unsigned int lastFrame;
} NatureVelTimeSlot;

static NatureVelMeadowEntry s_velMeadowQueue[NATURE_VEL_MAX_MEADOWS];
static int s_velMeadowCount = 0;
static NatureVelCoLauEntry s_velCoLauQueue[NATURE_VEL_MAX_COLAU];
static int s_velCoLauCount = 0;
static NatureVelTimeSlot s_velTimeSlots[NATURE_VEL_TIME_SLOTS];
static unsigned int s_velFrameSerial = 1;

static void Nature_ForgetVelTime(const void *key)
{
    for (int i = 0; i < NATURE_VEL_TIME_SLOTS; ++i)
        if (s_velTimeSlots[i].key == key)
            s_velTimeSlots[i] = (NatureVelTimeSlot){0};
}

static float Nature_ResolveVelPrevTime(const void *key, float currTime)
{
    if (!key || !isfinite(currTime))
        return currTime;
    if (GfxDebug_Get()->freezeWind)
        return 0.0f;
    int freeSlot = -1;
    for (int i = 0; i < NATURE_VEL_TIME_SLOTS; ++i)
    {
        if (s_velTimeSlots[i].key == key)
        {
            NatureVelTimeSlot *slot = &s_velTimeSlots[i];
            if (slot->lastFrame == s_velFrameSerial)
                return slot->previousTime;
            const float dt = currTime - slot->lastTime;
            slot->previousTime = slot->lastFrame + 1u == s_velFrameSerial &&
                                 dt >= 0.0f && dt <= 0.5f ? slot->lastTime : currTime;
            slot->lastTime = currTime;
            slot->lastFrame = s_velFrameSerial;
            return slot->previousTime;
        }
        if (freeSlot < 0 && s_velTimeSlots[i].key == NULL)
            freeSlot = i;
    }
    int slot = (freeSlot >= 0) ? freeSlot : 0;
    if (freeSlot < 0)
    {
        unsigned int oldest = s_velTimeSlots[0].lastFrame;
        for (int i = 1; i < NATURE_VEL_TIME_SLOTS; ++i)
        {
            if (s_velTimeSlots[i].lastFrame < oldest)
            {
                oldest = s_velTimeSlots[i].lastFrame;
                slot = i;
            }
        }
    }
    s_velTimeSlots[slot].key = key;
    s_velTimeSlots[slot].previousTime = currTime;
    s_velTimeSlots[slot].lastTime = currTime;
    s_velTimeSlots[slot].lastFrame = s_velFrameSerial;
    return currTime;
}

static int s_velTreeCount = 0;
static void Tree_DrawDynamicVelocityPass(Matrix currViewProjNoJitter, Matrix prevViewProjNoJitter);

void MapProp_BeginVelocityFrame(void)
{
    s_velMeadowCount = 0;
    s_velCoLauCount = 0;
    s_velTreeCount = 0;
    s_velFrameSerial++;
    if (s_velFrameSerial == 0)
    {
        memset(s_velTimeSlots, 0, sizeof(s_velTimeSlots));
        s_velFrameSerial = 1;
    }
}

// Update one full-width strip. The backing array is a persistent CPU mirror.
// Backends without a Y offset can opt into prefix uploads for all vegetation.
static int Nature_UploadAtlasRange(Texture2D texture, const float *pixels,
                                   int recordsPerRow, int first, int last)
{
    if (first > last || first < 0 || !pixels || !texture.id ||
        texture.width <= 0 || recordsPerRow <= 0 || last / recordsPerRow >= texture.height)
        return 0;
#if defined(MAP_VEGETATION_UPLOAD_FROM_ZERO) && MAP_VEGETATION_UPLOAD_FROM_ZERO
    const int y0 = 0;
#else
    const int y0 = first / recordsPerRow;
#endif
    const int rows = 1 + last / recordsPerRow - y0;
    const Rectangle rect = {0, (float)y0, (float)texture.width, (float)rows};
    UpdateTextureRec(texture, rect, pixels + (size_t)y0 * texture.width * 4u);
    const uint64_t bytes = (uint64_t)rows * texture.width * 4u * sizeof(float);
    return bytes > INT_MAX ? INT_MAX : (int)bytes;
}

#include "maps/toolkit/map_props_wind_wave.inl"
#include "maps/toolkit/map_props_meadow.inl"
#include "maps/toolkit/map_props_flowers.inl"
#include "maps/toolkit/map_props_colau.inl"
#include "maps/toolkit/map_props_water.inl"

bool MapProp_HasDynamicVelocityDraws(void)
{
    return s_velMeadowCount > 0 || s_velCoLauCount > 0 || s_velTreeCount > 0;
}

void MapProp_DrawDynamicVelocityPass(Matrix currViewProjNoJitter, Matrix prevViewProjNoJitter)
{
    MapProfile_Mark("map_pre_velocity");
    for (int i = 0; i < s_velMeadowCount; ++i)
        NatureParametric_DrawVelocity(&s_velMeadowQueue[i], currViewProjNoJitter, prevViewProjNoJitter);
    MapProfile_Mark("map_vel_meadow");
    for (int i = 0; i < s_velCoLauCount; ++i)
        CoLau_DrawVelocity(&s_velCoLauQueue[i], currViewProjNoJitter, prevViewProjNoJitter);
    Tree_DrawDynamicVelocityPass(currViewProjNoJitter, prevViewProjNoJitter);
    MapProfile_Mark("map_vel_other");
}
