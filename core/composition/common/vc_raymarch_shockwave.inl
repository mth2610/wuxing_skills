// ============================================================================
// vc_raymarch_shockwave.inl — Volumetric 3D Raymarched Mach Shockwave
// ============================================================================
// High-performance 3D raymarched volumetric shockwave VFX for Wuxing's
// Vulkan/GL HDR pipeline:
//   - 4 volumetric shapes: GROUND_RING, SPHERE_DOME, SONIC_RINGS (MACH_CONE), DOUBLE_PULSE
//   - 6 Wuxing palettes shared with Volumetric Qi Charge / Energy Burst
//   - Default pure-energy shockwave (smokeDensity = 0.0f; optional dust/smoke)
//   - Half-resolution RGBA16F raymarch + crisp full-res analytic air refraction
//     + single merged-AABB bilinear composite (4x fewer raymarched pixels)
//   - Half-res linear depth occlusion (no full-res R32F depth copy)
//   - Conditional scene snapshot (skipped when refraction is off or faded)
//   - Analytic Y-slab / outer-cylinder / hollow-interior ray clipping
// Included once by core/composition/visual_composer.c after vc_volumetric_raymarch_shared.inl.
// ============================================================================

#ifndef VC_RAYMARCH_SHOCKWAVE_INL
#define VC_RAYMARCH_SHOCKWAVE_INL

#define VC_RSW_MAX_INSTANCES 12

static const char *const k_rswShapeNames[VFX_RAYMARCH_SHOCK_SHAPE_COUNT] = {
    "GROUND RING",
    "SPHERE DOME",
    "SONIC RINGS",
    "DOUBLE PULSE"
};

typedef struct {
    bool                        active;
    int                         id;
    VFX_RaymarchShockwaveConfig config;
    float                       timer;
} VC_RaymarchShockwaveInst;

typedef struct {
    bool   tried;
    Shader shader;
    int    locNoiseTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locCenterScale;
    int    locPhaseParams;
    int    locStyleParams;
    int    locWaveParams;
    int    locBoundParams;
    int    locExtraParams;
    int    locEnvParams;
    int    locSeedParams;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
    int    locWaveR;
    int    locWaveU;
    int    locWaveF;
    int    locColCore;
    int    locColPrimary;
    int    locColSecondary;
    int    locColSmoke;
} VC_RaymarchShockwaveShader;

typedef struct {
    bool   tried;
    Shader shader;
    int    locNoiseTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locCenterScale;
    int    locRefractParams;
    int    locBoundParams;
    int    locEnvParams;
    int    locSeedParams;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
    int    locWaveR;
    int    locWaveU;
    int    locWaveF;
} VC_RaymarchShockwaveRefractShader;

typedef struct {
    bool   tried;
    Shader shader;
    int    locVolTex;
    int    locEnvParams;
} VC_RaymarchShockwaveCompositeShader;

static VC_RaymarchShockwaveInst            s_rswInstances[VC_RSW_MAX_INSTANCES];
static VC_RaymarchShockwaveShader          s_rswSh = { 0 };
static VC_RaymarchShockwaveRefractShader   s_rswRefractSh = { 0 };
static VC_RaymarchShockwaveCompositeShader s_rswCompSh = { 0 };
static VFX_RaymarchShockwaveConfig         s_liveRaymarchShockwaveConfig;
static bool                                s_rswLiveInit = false;
static int                                 s_rswNextId = 1;
static int                                 s_rswActiveCount = 0;

// Half-resolution offscreen RGBA16F premultiplied volume target (lazily allocated)
static RenderTexture2D s_rswHalfRT = { 0 };
static int             s_rswHalfW = 0;
static int             s_rswHalfH = 0;
static bool            s_rswHalfAllocFailed = false;
static bool            s_rswPreparedThisFrame = false;
static int             s_rswPreparedCount = 0;
static Vector3         s_rswMergedMin = { 0 };
static Vector3         s_rswMergedMax = { 0 };

const char *VFX_RaymarchShockwaveShape_Name(VFX_RaymarchShockwaveShape shape)
{
    int idx = (int)shape;
    if (idx < 0 || idx >= VFX_RAYMARCH_SHOCK_SHAPE_COUNT) idx = 0;
    return k_rswShapeNames[idx];
}

static inline float RSW_Smoothstep(float edge0, float edge1, float x)
{
    float u = Clamp((x - edge0) / fmaxf(edge1 - edge0, 1e-5f), 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static void RSW_ComputeWaveBasis(const VFX_RaymarchShockwaveConfig *cfg,
                                 Vector3 *outR, Vector3 *outU, Vector3 *outF)
{
    Vector3 u = cfg->direction;
    if (Vector3LengthSqr(u) < 1e-6f) {
        u = (Vector3){ 0.0f, 1.0f, 0.0f };
    } else {
        u = Vector3Normalize(u);
    }
    // For directional Mach cones, auto-tilt a default straight-up axis to a heroic forward angle
    if (cfg->shape == VFX_RAYMARCH_SHOCK_MACH_CONE && fabsf(u.y) > 0.98f) {
        u = Vector3Normalize((Vector3){ 0.86f, 0.14f, 0.49f });
    }
    Vector3 ref = (fabsf(u.y) < 0.92f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 r = Vector3Normalize(Vector3CrossProduct(ref, u));
    Vector3 f = Vector3Normalize(Vector3CrossProduct(u, r));
    *outR = r;
    *outU = u;
    *outF = f;
}

typedef struct {
    float waveR;
    float ringThick;
    float ringHeight;
    float outerR;
    float innerHoleR;
    float yMin;
    float yMax;
    float secR;
    float swirlOrLen;
    float lifeEnv;
    float extraW;
    float shockStrength;
} RSW_Metrics;

static void RSW_ComputeMetrics(const VFX_RaymarchShockwaveConfig *cfg, float t, RSW_Metrics *m)
{
    int shape = (int)cfg->shape;
    if (shape < 0 || shape >= VFX_RAYMARCH_SHOCK_SHAPE_COUNT) shape = 0;

    float turb = cfg->turbulence;
    float lifeEnv = RSW_Smoothstep(0.0f, 0.05f, t) * (1.0f - RSW_Smoothstep(0.62f, 1.0f, t));

    m->waveR      = 0.30f + 2.95f * powf(t, 0.56f);
    m->ringThick  = 0.20f + 0.38f * powf(t, 0.65f);
    m->ringHeight = 0.22f + 0.34f * powf(t, 0.55f);
    m->lifeEnv    = lifeEnv;

    if (shape == VFX_RAYMARCH_SHOCK_SPHERE_DOME) {
        m->waveR      = 0.32f + 2.75f * powf(t, 0.56f);
        m->ringThick  = 0.18f + 0.32f * powf(t, 0.65f);
        m->outerR     = m->waveR + m->ringThick * (1.45f + 0.32f * turb) + 0.20f;
        m->innerHoleR = fmaxf(0.0f, m->waveR - m->ringThick * (2.05f + 0.28f * turb) - 0.12f);
        m->yMin       = -m->outerR;
        m->yMax       =  m->outerR;
        m->secR       = 0.0f;
        m->swirlOrLen = 0.25f + 1.35f * t;
        m->extraW     = 0.0f;
    } else if (shape == VFX_RAYMARCH_SHOCK_MACH_CONE) {
        // Layered Sonic Pressure Rings + subtle outer slipstream anchored at launch origin:
        // 3 crisp hollow rings staggered along +direction so dragons/palms/projectiles shoot
        // cleanly through the open center without obstruction.
        float y1 = 0.22f + 0.58f * powf(t, 0.58f);
        float y3 = 1.62f + 1.50f * powf(t, 0.56f);
        float r1 = 0.42f + 1.62f * powf(t, 0.52f);
        float r3 = 0.26f + 0.88f * powf(t, 0.52f);
        m->ringThick  = 0.13f + 0.16f * powf(t, 0.65f);
        m->ringHeight = 0.13f + 0.14f * powf(t, 0.60f);
        m->waveR      = r1;
        m->outerR     = r1 + m->ringThick * (1.75f + 0.35f * turb) + 0.18f;
        m->innerHoleR = fmaxf(0.0f, r3 - m->ringThick * (1.90f + 0.30f * turb) - 0.12f);
        m->yMin       = y1 - m->ringHeight * (2.60f + 0.40f * turb) - 0.18f;
        m->yMax       = y3 + m->ringHeight * (2.10f + 0.30f * turb) + 0.14f;
        m->secR       = y1;
        m->swirlOrLen = fmaxf(y3 - y1, 0.40f);
        m->extraW     = Clamp(r3 / fmaxf(r1, 0.10f), 0.35f, 0.85f);
    } else if (shape == VFX_RAYMARCH_SHOCK_DOUBLE_PULSE) {
        float t2 = Clamp((t - 0.16f) / 0.84f, 0.0f, 1.0f);
        float waveR2 = 0.24f + 2.75f * powf(t2, 0.54f);
        float pulse2Life = RSW_Smoothstep(0.16f, 0.24f, t) * (1.0f - RSW_Smoothstep(0.72f, 1.0f, t));
        m->outerR     = m->waveR + m->ringThick * (1.60f + 0.35f * turb) + 0.22f;
        float minActiveR = (pulse2Life > 0.01f) ? waveR2 : m->waveR;
        m->innerHoleR = fmaxf(0.0f, minActiveR - m->ringThick * (2.65f + 0.35f * turb) - 0.15f);
        float slabH   = m->ringHeight * (2.45f + 0.30f * turb) + 0.24f;
        m->yMin       = -slabH * 0.58f;
        m->yMax       =  slabH;
        m->secR       = waveR2;
        m->swirlOrLen = 0.30f + 1.50f * t;
        m->extraW     = pulse2Life;
    } else {
        // GROUND_RING (default)
        float echoR = m->waveR * 0.74f;
        float echoLife = RSW_Smoothstep(0.10f, 0.22f, t) * (1.0f - RSW_Smoothstep(0.52f, 0.76f, t));
        m->outerR     = m->waveR + m->ringThick * (1.50f + 0.32f * turb) + 0.20f;
        float minActiveR = (echoLife > 0.01f) ? echoR : m->waveR;
        m->innerHoleR = fmaxf(0.0f, minActiveR - m->ringThick * (2.35f + 0.30f * turb) - 0.12f);
        float slabH   = m->ringHeight * (2.25f + 0.30f * turb) + 0.22f;
        m->yMin       = -slabH * 0.55f;
        m->yMax       =  slabH;
        m->secR       = echoR;
        m->swirlOrLen = 0.25f + 1.25f * t;
        m->extraW     = echoLife * 0.65f;
    }

    if (cfg->refractionStrength > 0.005f && t < 0.90f) {
        float rFade = 1.0f - RSW_Smoothstep(0.62f, 0.92f, t);
        m->shockStrength = 0.072f * expf(-t * 2.1f) * rFade * cfg->refractionStrength;
    } else {
        m->shockStrength = 0.0f;
    }
}

static void RSW_ComputeWorldAABB(Vector3 pos, float scale, Vector3 waveR, Vector3 waveU, Vector3 waveF,
                                 const RSW_Metrics *m, float padMul, float padAdd,
                                 Vector3 *outMin, Vector3 *outMax)
{
    float halfXZ = m->outerR * scale * padMul + padAdd;
    float midY   = 0.5f * (m->yMin + m->yMax) * scale;
    float halfY  = 0.5f * (m->yMax - m->yMin) * scale * padMul + padAdd;

    Vector3 c = {
        pos.x + waveU.x * midY,
        pos.y + waveU.y * midY,
        pos.z + waveU.z * midY
    };
    float ex = (fabsf(waveR.x) + fabsf(waveF.x)) * halfXZ + fabsf(waveU.x) * halfY;
    float ey = (fabsf(waveR.y) + fabsf(waveF.y)) * halfXZ + fabsf(waveU.y) * halfY;
    float ez = (fabsf(waveR.z) + fabsf(waveF.z)) * halfXZ + fabsf(waveU.z) * halfY;

    *outMin = (Vector3){ c.x - ex, c.y - ey, c.z - ez };
    *outMax = (Vector3){ c.x + ex, c.y + ey, c.z + ez };
}

static bool RSW_AnyNeedsRefraction(void)
{
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        const VC_RaymarchShockwaveInst *inst = &s_rswInstances[i];
        if (!inst->active) continue;
        float dur = fmaxf(inst->config.duration, 0.25f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        RSW_Metrics m;
        RSW_ComputeMetrics(&inst->config, t, &m);
        if (fabsf(m.shockStrength) > 0.002f) return true;
    }
    return false;
}

static bool RSW_AnyVisible(void)
{
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        const VC_RaymarchShockwaveInst *inst = &s_rswInstances[i];
        if (!inst->active) continue;
        float dur = fmaxf(inst->config.duration, 0.25f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        if (t < 0.995f) return true;
    }
    return false;
}

VFX_RaymarchShockwaveConfig VFX_RaymarchShockwave_DefaultConfig(void)
{
    return (VFX_RaymarchShockwaveConfig){
        .position           = { 0.0f, 0.25f, 0.0f },
        .direction          = { 0.0f, 1.0f, 0.0f },
        .shape              = VFX_RAYMARCH_SHOCK_GROUND_RING,
        .palette            = VFX_VOL_ENERGY_PALETTE_FROST_PLASMA,
        .scale              = 0.95f,
        .duration           = 1.65f,
        .exposure           = 0.92f,
        .smokeDensity       = 0.0f,
        .turbulence         = 1.15f,
        .refractionStrength = 1.00f,
        .maxSteps           = 22,
        .adaptiveStep       = true,
        .enableLight        = true,
        .seed               = 0u
    };
}

VFX_RaymarchShockwaveConfig *VFX_RaymarchShockwave_GetLiveConfig(void)
{
    if (!s_rswLiveInit) {
        s_liveRaymarchShockwaveConfig = VFX_RaymarchShockwave_DefaultConfig();
        s_rswLiveInit = true;
    }
    return &s_liveRaymarchShockwaveConfig;
}

int VFX_RaymarchShockwave_GetParams(VFX_RaymarchShockwaveConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Shape", .group = "Raymarch Shockwave", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->shape,
        .minInt = 0, .maxInt = VFX_RAYMARCH_SHOCK_SHAPE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_rswShapeNames, .enumCount = VFX_RAYMARCH_SHOCK_SHAPE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Palette", .group = "Raymarch Shockwave", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->palette,
        .minInt = 0, .maxInt = VFX_VOL_ENERGY_PALETTE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vrPaletteNames, .enumCount = VFX_VOL_ENERGY_PALETTE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Scale", .group = "Raymarch Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->scale, .minFloat = 0.35f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Duration", .group = "Raymarch Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->duration, .minFloat = 0.45f, .maxFloat = 4.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Exposure", .group = "Raymarch Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->exposure, .minFloat = 0.30f, .maxFloat = 1.80f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Smoke Density", .group = "Raymarch Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->smokeDensity, .minFloat = 0.00f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Turbulence", .group = "Raymarch Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->turbulence, .minFloat = 0.25f, .maxFloat = 2.20f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Refraction", .group = "Raymarch Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->refractionStrength, .minFloat = 0.00f, .maxFloat = 1.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Max Steps", .group = "Raymarch Shockwave", .type = VFX_PARAM_INT,
        .valPtr = (void *)&cfg->maxSteps, .minInt = 14, .maxInt = 64, .stepFloat = 2.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Adaptive Step", .group = "Raymarch Shockwave", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->adaptiveStep
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Dynamic Light", .group = "Raymarch Shockwave", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->enableLight
    };
    return n;
}

static void RaymarchShockwave_EnsureShaders(void)
{
    if (!s_rswSh.tried) {
        s_rswSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/raymarch_shockwave.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_rswSh.shader          = sh;
            s_rswSh.locNoiseTex     = GetShaderLocation(sh, "texture0");
            s_rswSh.locSceneTex     = GetShaderLocation(sh, "u_sceneTex");
            s_rswSh.locDepthTex     = GetShaderLocation(sh, "u_depthTex");
            s_rswSh.locCenterScale  = GetShaderLocation(sh, "u_centerScale");
            s_rswSh.locPhaseParams  = GetShaderLocation(sh, "u_phaseParams");
            s_rswSh.locStyleParams  = GetShaderLocation(sh, "u_styleParams");
            s_rswSh.locWaveParams   = GetShaderLocation(sh, "u_waveParams");
            s_rswSh.locBoundParams  = GetShaderLocation(sh, "u_boundParams");
            s_rswSh.locExtraParams  = GetShaderLocation(sh, "u_extraParams");
            s_rswSh.locEnvParams    = GetShaderLocation(sh, "u_envParams");
            s_rswSh.locSeedParams   = GetShaderLocation(sh, "u_seedParams");
            s_rswSh.locCamPos       = GetShaderLocation(sh, "u_camPos");
            s_rswSh.locCamR         = GetShaderLocation(sh, "u_camR");
            s_rswSh.locCamU         = GetShaderLocation(sh, "u_camU");
            s_rswSh.locCamF         = GetShaderLocation(sh, "u_camF");
            s_rswSh.locWaveR        = GetShaderLocation(sh, "u_waveR");
            s_rswSh.locWaveU        = GetShaderLocation(sh, "u_waveU");
            s_rswSh.locWaveF        = GetShaderLocation(sh, "u_waveF");
            s_rswSh.locColCore      = GetShaderLocation(sh, "u_colCore");
            s_rswSh.locColPrimary   = GetShaderLocation(sh, "u_colPrimary");
            s_rswSh.locColSecondary = GetShaderLocation(sh, "u_colSecondary");
            s_rswSh.locColSmoke     = GetShaderLocation(sh, "u_colSmoke");
        }
    }

    if (!s_rswRefractSh.tried) {
        s_rswRefractSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/raymarch_shockwave_refract.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_rswRefractSh.shader           = sh;
            s_rswRefractSh.locNoiseTex      = GetShaderLocation(sh, "texture0");
            s_rswRefractSh.locSceneTex      = GetShaderLocation(sh, "u_sceneTex");
            s_rswRefractSh.locDepthTex      = GetShaderLocation(sh, "u_depthTex");
            s_rswRefractSh.locCenterScale   = GetShaderLocation(sh, "u_centerScale");
            s_rswRefractSh.locRefractParams = GetShaderLocation(sh, "u_refractParams");
            s_rswRefractSh.locBoundParams   = GetShaderLocation(sh, "u_boundParams");
            s_rswRefractSh.locEnvParams     = GetShaderLocation(sh, "u_envParams");
            s_rswRefractSh.locSeedParams    = GetShaderLocation(sh, "u_seedParams");
            s_rswRefractSh.locCamPos        = GetShaderLocation(sh, "u_camPos");
            s_rswRefractSh.locCamR          = GetShaderLocation(sh, "u_camR");
            s_rswRefractSh.locCamU          = GetShaderLocation(sh, "u_camU");
            s_rswRefractSh.locCamF          = GetShaderLocation(sh, "u_camF");
            s_rswRefractSh.locWaveR         = GetShaderLocation(sh, "u_waveR");
            s_rswRefractSh.locWaveU         = GetShaderLocation(sh, "u_waveU");
            s_rswRefractSh.locWaveF         = GetShaderLocation(sh, "u_waveF");
        }
    }

    if (!s_rswCompSh.tried) {
        s_rswCompSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/volumetric_energy_burst_composite.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_rswCompSh.shader       = sh;
            s_rswCompSh.locVolTex    = GetShaderLocation(sh, "texture0");
            s_rswCompSh.locEnvParams = GetShaderLocation(sh, "u_envParams");
        }
    }
}

static bool RaymarchShockwave_EnsureHalfTarget(int sceneW, int sceneH)
{
    int halfW = (sceneW + 1) / 2;
    int halfH = (sceneH + 1) / 2;
    if (halfW < 16 || halfH < 16) return false;
    if (s_rswHalfRT.id != 0 && s_rswHalfW == halfW && s_rswHalfH == halfH) return true;
    if (s_rswHalfAllocFailed && s_rswHalfW == halfW && s_rswHalfH == halfH) return false;

    if (s_rswHalfRT.id != 0) {
        UnloadRenderTexture(s_rswHalfRT);
        s_rswHalfRT = (RenderTexture2D){ 0 };
    }
    s_rswHalfW = halfW;
    s_rswHalfH = halfH;
    s_rswHalfRT = SceneTargets_CreatePostColorTarget(halfW, halfH, true);
    if (s_rswHalfRT.id == 0 || s_rswHalfRT.texture.id == 0) {
        s_rswHalfAllocFailed = true;
        s_rswHalfRT = (RenderTexture2D){ 0 };
        return false;
    }
    s_rswHalfAllocFailed = false;
    SetTextureFilter(s_rswHalfRT.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_rswHalfRT.texture, TEXTURE_WRAP_CLAMP);
    return true;
}

static int RSW_ResolveStepCount(int requestedSteps, float t)
{
    int steps = requestedSteps;
    if (steps < 14) steps = 14;
    if (steps > 64) steps = 64;
    GfxQuality tier = GfxQuality_Get();
    if (tier == GFX_LOW && steps > 16) steps = 16;
    else if (tier == GFX_MED && steps > 18) steps = 18;
    if (t > 0.64f && steps > 16) {
        float fadeT = Clamp((t - 0.64f) / 0.36f, 0.0f, 1.0f);
        int reduced = (int)floorf((float)steps * (1.0f - 0.25f * fadeT) + 0.5f);
        if (reduced < 14) reduced = 14;
        steps = reduced;
    }
    return steps;
}

int VFX_ComposeRaymarchShockwave(const VFX_RaymarchShockwaveConfig *config)
{
    VFX_RaymarchShockwaveConfig cfg = config ? *config : VFX_RaymarchShockwave_DefaultConfig();
    if ((int)cfg.shape < 0 || (int)cfg.shape >= VFX_RAYMARCH_SHOCK_SHAPE_COUNT) {
        cfg.shape = VFX_RAYMARCH_SHOCK_GROUND_RING;
    }
    if ((int)cfg.palette < 0 || (int)cfg.palette >= VFX_VOL_ENERGY_PALETTE_COUNT) {
        cfg.palette = VFX_VOL_ENERGY_PALETTE_FROST_PLASMA;
    }
    cfg.scale              = Clamp(cfg.scale, 0.20f, 4.0f);
    cfg.duration           = Clamp(cfg.duration, 0.25f, 10.0f);
    cfg.exposure           = Clamp(cfg.exposure, 0.20f, 2.50f);
    cfg.smokeDensity       = Clamp(cfg.smokeDensity, 0.0f, 3.00f);
    cfg.turbulence         = Clamp(cfg.turbulence, 0.20f, 2.50f);
    cfg.refractionStrength = Clamp(cfg.refractionStrength, 0.0f, 2.0f);
    if (cfg.maxSteps < 14) cfg.maxSteps = 28;
    if (cfg.maxSteps > 64) cfg.maxSteps = 64;

    int slot = -1;
    float oldestTimer = -1.0f;
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        if (!s_rswInstances[i].active) {
            slot = i;
            break;
        }
        if (s_rswInstances[i].timer > oldestTimer) {
            oldestTimer = s_rswInstances[i].timer;
            slot = i;
        }
    }
    if (slot < 0) slot = 0;

    VC_RaymarchShockwaveInst *inst = &s_rswInstances[slot];
    inst->active = true;
    inst->id     = s_rswNextId++;
    if (s_rswNextId <= 0) s_rswNextId = 1;
    inst->config = cfg;
    inst->timer  = 0.0f;

    int alive = 0;
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        if (s_rswInstances[i].active) alive++;
    }
    s_rswActiveCount = alive;
    SceneTargets_RequestDepth();
    if (RSW_AnyNeedsRefraction()) {
        SceneTargets_RequestSceneSnapshot();
    }
    return inst->id;
}

int VFX_ComposeRaymarchShockwaveSimple(Vector3 center, VC_MaterialId mat,
                                       VFX_RaymarchShockwaveShape shape, float scale, float duration)
{
    VFX_RaymarchShockwaveConfig cfg = VFX_RaymarchShockwave_DefaultConfig();
    cfg.position = center;
    cfg.palette  = VFX_VolumetricEnergyPalette_FromMaterial(mat);
    cfg.shape    = shape;
    cfg.scale    = (scale > 0.05f) ? scale : cfg.scale;
    cfg.duration = (duration > 0.1f) ? duration : cfg.duration;
    return VFX_ComposeRaymarchShockwave(&cfg);
}

void VFX_KillRaymarchShockwave(int handle)
{
    if (handle <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        if (s_rswInstances[i].active && s_rswInstances[i].id == handle) {
            s_rswInstances[i].active = false;
        }
        if (s_rswInstances[i].active) alive++;
    }
    s_rswActiveCount = alive;
}

void VFX_RaymarchShockwave_KillAll(void)
{
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        s_rswInstances[i].active = false;
    }
    s_rswActiveCount = 0;
    s_rswPreparedThisFrame = false;
    s_rswPreparedCount = 0;
}

int VC_RaymarchShockwave_GetActiveCount(void)
{
    return s_rswActiveCount;
}

void VC_RaymarchShockwave_Unload(void)
{
    if (s_rswHalfRT.id != 0) {
        UnloadRenderTexture(s_rswHalfRT);
        s_rswHalfRT = (RenderTexture2D){ 0 };
    }
    s_rswHalfW = 0;
    s_rswHalfH = 0;
    s_rswHalfAllocFailed = false;
    s_rswPreparedThisFrame = false;
    s_rswPreparedCount = 0;
}

void VC_RaymarchShockwave_Update(float dt)
{
    if (s_rswActiveCount <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        VC_RaymarchShockwaveInst *inst = &s_rswInstances[i];
        if (!inst->active) continue;
        inst->timer += dt;
        float dur = fmaxf(inst->config.duration, 0.25f);
        if (inst->timer >= dur) {
            inst->active = false;
            continue;
        }
        if (inst->config.enableLight) {
            float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
            float intensity = 1.45f * expf(-t * 3.0f);
            if (intensity > 0.10f) {
                VR_PaletteColors pal = VR_GetPalette(inst->config.palette);
                VFXLight_Spawn(inst->config.position, pal.lightColor,
                               inst->config.scale * (2.4f + 3.4f * sqrtf(t)),
                               0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
            }
        }
        alive++;
    }
    s_rswActiveCount = alive;
    if (alive > 0 && RSW_AnyVisible()) {
        SceneTargets_RequestDepth();
        if (RSW_AnyNeedsRefraction()) {
            SceneTargets_RequestSceneSnapshot();
        }
    }
}

void VC_RaymarchShockwave_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_rswActiveCount <= 0 || !RSW_AnyVisible()) return;
    SceneTargets_RequestDepth();
    if (RSW_AnyNeedsRefraction()) {
        SceneTargets_RequestSceneSnapshot();
    }
}

bool VC_RaymarchShockwave_HasPrepared(void)
{
    return s_rswPreparedThisFrame && s_rswPreparedCount > 0;
}

void VC_RaymarchShockwave_Prepare(Camera3D cam)
{
    s_rswPreparedThisFrame = false;
    s_rswPreparedCount = 0;
    if (s_rswActiveCount <= 0) return;

    int sceneW = SceneTargets_GetWidth();
    int sceneH = SceneTargets_GetHeight();
    if (sceneW < 1) sceneW = GetScreenWidth();
    if (sceneH < 1) sceneH = GetScreenHeight();

    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    RaymarchShockwave_EnsureShaders();
    if (s_rswSh.shader.id == 0 || s_rswCompSh.shader.id == 0 || noiseTex.id == 0) return;

    int   order[VC_RSW_MAX_INSTANCES];
    float distSq[VC_RSW_MAX_INSTANCES];
    int   visCount = 0;
    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        const VC_RaymarchShockwaveInst *inst = &s_rswInstances[i];
        if (!inst->active) continue;
        float dur = fmaxf(inst->config.duration, 0.25f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        if (t >= 0.995f) continue;
        order[visCount]  = i;
        distSq[visCount] = Vector3DistanceSqr(cam.position, inst->config.position);
        visCount++;
    }
    if (visCount <= 0) return;

    // Sort back-to-front for physically ordered premultiplied overlap
    for (int a = 1; a < visCount; a++) {
        int keyIdx = order[a];
        float keyD = distSq[a];
        int b = a - 1;
        while (b >= 0 && distSq[b] < keyD) {
            order[b + 1]  = order[b];
            distSq[b + 1] = distSq[b];
            b--;
        }
        order[b + 1]  = keyIdx;
        distSq[b + 1] = keyD;
    }

    if (!RaymarchShockwave_EnsureHalfTarget(sceneW, sceneH)) return;

    Vector3 camR, camU, camF;
    VR_ComputeCameraBasis(cam, &camR, &camU, &camF);

    Texture2D bgTex = SceneTargets_GetSceneSnapshotTexture();
    if (bgTex.id == 0) bgTex = SceneTargets_GetPostBackgroundLuma();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasBg    = (bgTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;
    float frameIdx = (float)(s_vrFrameCounter++ & 0x3FFFu);

    Matrix matView = MatrixLookAt(cam.position, cam.target, cam.up);
    Matrix matProj = MatrixIdentity();
    bool hasExactProj = false;
    SceneDepthCamera dc;
    if (SceneTargets_GetCurrentDepthCamera(&dc) && dc.hasViewProjection) {
        matProj = MatrixMultiply(MatrixInvert(matView), dc.viewProjection);
        hasExactProj = true;
    }

    BeginTextureMode(s_rswHalfRT);
    ClearBackground(BLANK);

    rlDrawRenderBatchActive();
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    if (hasExactProj) {
        rlMultMatrixf(MatrixToFloat(matProj));
    } else {
        double aspect = (double)sceneW / (double)(sceneH > 0 ? sceneH : 1);
        if (cam.projection == CAMERA_ORTHOGRAPHIC) {
            double top = (double)cam.fovy * 0.5;
            double right = top * aspect;
            rlOrtho(-right, right, -top, top, 0.0001, 150.0);
        } else {
            double top = 1.0 * tan((double)cam.fovy * 0.5 * DEG2RAD);
            double right = top * aspect;
            rlFrustum(-right, right, -top, top, 1.0, 1000.0);
        }
    }
    rlMatrixMode(RL_MODELVIEW);
    rlPushMatrix();
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(matView));

    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    BeginShaderMode(s_rswSh.shader);

    if (s_rswSh.locNoiseTex >= 0) SetShaderValueTexture(s_rswSh.shader, s_rswSh.locNoiseTex, noiseTex);
    if (s_rswSh.locSceneTex >= 0) SetShaderValueTexture(s_rswSh.shader, s_rswSh.locSceneTex, (hasBg > 0.5f) ? bgTex : noiseTex);
    if (s_rswSh.locDepthTex >= 0) SetShaderValueTexture(s_rswSh.shader, s_rswSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_rswSh.locCamPos >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_rswSh.locCamR >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_rswSh.locCamU >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_rswSh.locCamF >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasBg, (float)s_rswHalfW, (float)s_rswHalfH, hasDepth };
    if (s_rswSh.locEnvParams >= 0) SetShaderValue(s_rswSh.shader, s_rswSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    bool firstBox = true;
    for (int k = 0; k < visCount; k++) {
        const VC_RaymarchShockwaveInst *inst = &s_rswInstances[order[k]];
        const VFX_RaymarchShockwaveConfig *cfg = &inst->config;
        float dur = fmaxf(cfg->duration, 0.25f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);

        RSW_Metrics m;
        RSW_ComputeMetrics(cfg, t, &m);
        if (m.lifeEnv <= 0.002f) continue;

        Vector3 waveR, waveU, waveF;
        RSW_ComputeWaveBasis(cfg, &waveR, &waveU, &waveF);

        int steps = RSW_ResolveStepCount(cfg->maxSteps, t);
        VR_PaletteColors pal = VR_GetPalette(cfg->palette);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float centerScale[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
        float phaseParams[4] = { t, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4] = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, 0.0f };
        float waveParams[4]  = { m.waveR, m.ringThick, m.ringHeight, (float)cfg->shape };
        float boundParams[4] = { m.outerR, m.innerHoleR, m.yMin, m.yMax };
        float extraParams[4] = { m.secR, m.swirlOrLen, m.lifeEnv, m.extraW };
        float seedParams[4]  = { seedOff.x, seedOff.y, seedOff.z, 0.0f }; // w=0: pure half-res volume

        if (s_rswSh.locCenterScale >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locCenterScale,  centerScale,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locPhaseParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locPhaseParams,  phaseParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locStyleParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locStyleParams,  styleParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locWaveParams >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locWaveParams,   waveParams,     SHADER_UNIFORM_VEC4);
        if (s_rswSh.locBoundParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locBoundParams,  boundParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locExtraParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locExtraParams,  extraParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locSeedParams >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locSeedParams,   seedParams,     SHADER_UNIFORM_VEC4);
        if (s_rswSh.locWaveR >= 0)        SetShaderValue(s_rswSh.shader, s_rswSh.locWaveR,        &waveR,         SHADER_UNIFORM_VEC3);
        if (s_rswSh.locWaveU >= 0)        SetShaderValue(s_rswSh.shader, s_rswSh.locWaveU,        &waveU,         SHADER_UNIFORM_VEC3);
        if (s_rswSh.locWaveF >= 0)        SetShaderValue(s_rswSh.shader, s_rswSh.locWaveF,        &waveF,         SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColCore >= 0)      SetShaderValue(s_rswSh.shader, s_rswSh.locColCore,      &pal.core,      SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColPrimary >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locColPrimary,   &pal.primary,   SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColSecondary >= 0) SetShaderValue(s_rswSh.shader, s_rswSh.locColSecondary, &pal.secondary, SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColSmoke >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locColSmoke,     &pal.smoke,     SHADER_UNIFORM_VEC3);

        Vector3 bmin, bmax;
        RSW_ComputeWorldAABB(cfg->position, cfg->scale, waveR, waveU, waveF, &m, 1.05f, 0.04f, &bmin, &bmax);
        rlSetTexture(noiseTex.id);
        VR_EmitBoundingBox(bmin, bmax);
        rlDrawRenderBatchActive();

        Vector3 cmin, cmax;
        RSW_ComputeWorldAABB(cfg->position, cfg->scale, waveR, waveU, waveF, &m, 1.08f, 0.12f, &cmin, &cmax);
        if (firstBox) {
            s_rswMergedMin = cmin;
            s_rswMergedMax = cmax;
            firstBox = false;
        } else {
            s_rswMergedMin.x = fminf(s_rswMergedMin.x, cmin.x);
            s_rswMergedMin.y = fminf(s_rswMergedMin.y, cmin.y);
            s_rswMergedMin.z = fminf(s_rswMergedMin.z, cmin.z);
            s_rswMergedMax.x = fmaxf(s_rswMergedMax.x, cmax.x);
            s_rswMergedMax.y = fmaxf(s_rswMergedMax.y, cmax.y);
            s_rswMergedMax.z = fmaxf(s_rswMergedMax.z, cmax.z);
        }
        s_rswPreparedCount++;
    }

    rlSetTexture(0);
    EndShaderMode();
    EndBlendMode();
    rlSetCullFace(RL_CULL_FACE_BACK);
    rlEnableDepthMask();
    rlEnableBackfaceCulling();

    rlDrawRenderBatchActive();
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    rlLoadIdentity();
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlDisableDepthTest();

    EndTextureMode();
    s_rswPreparedThisFrame = (s_rswPreparedCount > 0);
}

void VC_RaymarchShockwave_DrawRefraction(Camera3D cam)
{
    if (s_rswActiveCount <= 0) return;
    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    RaymarchShockwave_EnsureShaders();
    if (s_rswSh.shader.id == 0 || noiseTex.id == 0) return;

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasScene = (sceneTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;

    float sceneResX = (float)SceneTargets_GetWidth();
    float sceneResY = (float)SceneTargets_GetHeight();
    if (sceneResX < 1.0f) sceneResX = (float)GetScreenWidth();
    if (sceneResY < 1.0f) sceneResY = (float)GetScreenHeight();

    bool useHalfComposite = s_rswPreparedThisFrame && s_rswPreparedCount > 0 &&
                            s_rswHalfRT.id != 0 && s_rswCompSh.shader.id != 0;
    s_rswPreparedThisFrame = false;

    if (useHalfComposite) {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
        if (!scope.active) return;

        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
        rlSetCullFace(RL_CULL_FACE_FRONT);
        rlDisableDepthTest();
        rlDisableDepthMask();

        // Pass A: Crisp full-resolution analytic shockwave optical refraction
        if (hasScene > 0.5f && s_rswRefractSh.shader.id != 0 && RSW_AnyNeedsRefraction()) {
            Vector3 camR, camU, camF;
            VR_ComputeCameraBasis(cam, &camR, &camU, &camF);
            float envParams[4] = { 1.0f, sceneResX, sceneResY, hasDepth };

            BeginShaderMode(s_rswRefractSh.shader);
            if (s_rswRefractSh.locNoiseTex >= 0) SetShaderValueTexture(s_rswRefractSh.shader, s_rswRefractSh.locNoiseTex, noiseTex);
            if (s_rswRefractSh.locSceneTex >= 0) SetShaderValueTexture(s_rswRefractSh.shader, s_rswRefractSh.locSceneTex, sceneTex);
            if (s_rswRefractSh.locDepthTex >= 0) SetShaderValueTexture(s_rswRefractSh.shader, s_rswRefractSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
            if (s_rswRefractSh.locCamPos >= 0)   SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
            if (s_rswRefractSh.locCamR >= 0)     SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
            if (s_rswRefractSh.locCamU >= 0)     SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
            if (s_rswRefractSh.locCamF >= 0)     SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);
            if (s_rswRefractSh.locEnvParams >= 0) SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

            for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
                const VC_RaymarchShockwaveInst *inst = &s_rswInstances[i];
                if (!inst->active) continue;
                const VFX_RaymarchShockwaveConfig *cfg = &inst->config;
                float dur = fmaxf(cfg->duration, 0.25f);
                float t = Clamp(inst->timer / dur, 0.0f, 1.0f);

                RSW_Metrics m;
                RSW_ComputeMetrics(cfg, t, &m);
                if (fabsf(m.shockStrength) <= 0.002f) continue;

                Vector3 waveR, waveU, waveF;
                RSW_ComputeWaveBasis(cfg, &waveR, &waveU, &waveF);
                Vector3 seedOff = VR_SeedOffset(cfg->seed);

                float centerScale[4]   = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
                float refractParams[4] = { t, m.waveR, m.shockStrength, (float)cfg->shape };
                float boundParams[4]   = { m.outerR, m.ringThick, m.yMin, m.yMax };
                float seedParams[4]    = { seedOff.x, seedOff.y, seedOff.z, m.ringHeight };

                if (s_rswRefractSh.locCenterScale >= 0)   SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locCenterScale,   centerScale,   SHADER_UNIFORM_VEC4);
                if (s_rswRefractSh.locRefractParams >= 0) SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locRefractParams, refractParams, SHADER_UNIFORM_VEC4);
                if (s_rswRefractSh.locBoundParams >= 0)   SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locBoundParams,   boundParams,   SHADER_UNIFORM_VEC4);
                if (s_rswRefractSh.locSeedParams >= 0)    SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locSeedParams,    seedParams,    SHADER_UNIFORM_VEC4);
                if (s_rswRefractSh.locWaveR >= 0)         SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locWaveR,         &waveR,        SHADER_UNIFORM_VEC3);
                if (s_rswRefractSh.locWaveU >= 0)         SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locWaveU,         &waveU,        SHADER_UNIFORM_VEC3);
                if (s_rswRefractSh.locWaveF >= 0)         SetShaderValue(s_rswRefractSh.shader, s_rswRefractSh.locWaveF,         &waveF,        SHADER_UNIFORM_VEC3);

                Vector3 bmin, bmax;
                RSW_ComputeWorldAABB(cfg->position, cfg->scale, waveR, waveU, waveF, &m, 1.06f, 0.04f, &bmin, &bmax);
                rlSetTexture(noiseTex.id);
                VR_EmitBoundingBox(bmin, bmax);
                rlDrawRenderBatchActive();
            }

            rlSetTexture(0);
            EndShaderMode();
        }

        // Pass B: Single merged-AABB bilinear composite of the half-res volume target
        {
            float envParams[4] = { 0.0f, sceneResX, sceneResY, 0.0f };
            BeginShaderMode(s_rswCompSh.shader);
            if (s_rswCompSh.locVolTex >= 0)    SetShaderValueTexture(s_rswCompSh.shader, s_rswCompSh.locVolTex, s_rswHalfRT.texture);
            if (s_rswCompSh.locEnvParams >= 0) SetShaderValue(s_rswCompSh.shader, s_rswCompSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

            rlSetTexture(s_rswHalfRT.texture.id);
            VR_EmitBoundingBox(s_rswMergedMin, s_rswMergedMax);
            rlDrawRenderBatchActive();

            rlSetTexture(0);
            EndShaderMode();
        }

        rlSetCullFace(RL_CULL_FACE_BACK);
        rlEnableDepthTest();
        rlEnableDepthMask();
        rlEnableBackfaceCulling();
        VFXRender_EndDraw(&scope);
        return;
    }

    // Fallback direct full-resolution path
    if (!RSW_AnyVisible()) return;
    Vector3 camR, camU, camF;
    VR_ComputeCameraBasis(cam, &camR, &camU, &camF);
    Texture2D bgTex = (hasScene > 0.5f) ? sceneTex : SceneTargets_GetPostBackgroundLuma();
    float hasBg = (bgTex.id != 0) ? 1.0f : 0.0f;
    float frameIdx = (float)(s_vrFrameCounter++ & 0x3FFFu);

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;

    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    rlDisableDepthMask();
    BeginShaderMode(s_rswSh.shader);

    if (s_rswSh.locNoiseTex >= 0) SetShaderValueTexture(s_rswSh.shader, s_rswSh.locNoiseTex, noiseTex);
    if (s_rswSh.locSceneTex >= 0) SetShaderValueTexture(s_rswSh.shader, s_rswSh.locSceneTex, (hasBg > 0.5f) ? bgTex : noiseTex);
    if (s_rswSh.locDepthTex >= 0) SetShaderValueTexture(s_rswSh.shader, s_rswSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_rswSh.locCamPos >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_rswSh.locCamR >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_rswSh.locCamU >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_rswSh.locCamF >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasBg, sceneResX, sceneResY, hasDepth };
    if (s_rswSh.locEnvParams >= 0) SetShaderValue(s_rswSh.shader, s_rswSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    for (int i = 0; i < VC_RSW_MAX_INSTANCES; i++) {
        const VC_RaymarchShockwaveInst *inst = &s_rswInstances[i];
        if (!inst->active) continue;
        const VFX_RaymarchShockwaveConfig *cfg = &inst->config;
        float dur = fmaxf(cfg->duration, 0.25f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);

        RSW_Metrics m;
        RSW_ComputeMetrics(cfg, t, &m);
        if (m.lifeEnv <= 0.002f) continue;

        Vector3 waveR, waveU, waveF;
        RSW_ComputeWaveBasis(cfg, &waveR, &waveU, &waveF);

        int steps = RSW_ResolveStepCount(cfg->maxSteps, t);
        VR_PaletteColors pal = VR_GetPalette(cfg->palette);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float centerScale[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
        float phaseParams[4] = { t, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4] = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, (hasScene > 0.5f) ? cfg->refractionStrength : 0.0f };
        float waveParams[4]  = { m.waveR, m.ringThick, m.ringHeight, (float)cfg->shape };
        float boundParams[4] = { m.outerR, m.innerHoleR, m.yMin, m.yMax };
        float extraParams[4] = { m.secR, m.swirlOrLen, m.lifeEnv, m.extraW };
        float seedParams[4]  = { seedOff.x, seedOff.y, seedOff.z, (hasScene > 0.5f) ? 1.0f : 0.0f };

        if (s_rswSh.locCenterScale >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locCenterScale,  centerScale,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locPhaseParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locPhaseParams,  phaseParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locStyleParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locStyleParams,  styleParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locWaveParams >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locWaveParams,   waveParams,     SHADER_UNIFORM_VEC4);
        if (s_rswSh.locBoundParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locBoundParams,  boundParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locExtraParams >= 0)  SetShaderValue(s_rswSh.shader, s_rswSh.locExtraParams,  extraParams,    SHADER_UNIFORM_VEC4);
        if (s_rswSh.locSeedParams >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locSeedParams,   seedParams,     SHADER_UNIFORM_VEC4);
        if (s_rswSh.locWaveR >= 0)        SetShaderValue(s_rswSh.shader, s_rswSh.locWaveR,        &waveR,         SHADER_UNIFORM_VEC3);
        if (s_rswSh.locWaveU >= 0)        SetShaderValue(s_rswSh.shader, s_rswSh.locWaveU,        &waveU,         SHADER_UNIFORM_VEC3);
        if (s_rswSh.locWaveF >= 0)        SetShaderValue(s_rswSh.shader, s_rswSh.locWaveF,        &waveF,         SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColCore >= 0)      SetShaderValue(s_rswSh.shader, s_rswSh.locColCore,      &pal.core,      SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColPrimary >= 0)   SetShaderValue(s_rswSh.shader, s_rswSh.locColPrimary,   &pal.primary,   SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColSecondary >= 0) SetShaderValue(s_rswSh.shader, s_rswSh.locColSecondary, &pal.secondary, SHADER_UNIFORM_VEC3);
        if (s_rswSh.locColSmoke >= 0)     SetShaderValue(s_rswSh.shader, s_rswSh.locColSmoke,     &pal.smoke,     SHADER_UNIFORM_VEC3);

        Vector3 bmin, bmax;
        RSW_ComputeWorldAABB(cfg->position, cfg->scale, waveR, waveU, waveF, &m, 1.06f, 0.04f, &bmin, &bmax);
        rlSetTexture(noiseTex.id);
        VR_EmitBoundingBox(bmin, bmax);
        rlDrawRenderBatchActive();
    }

    rlSetTexture(0);
    EndShaderMode();
    rlSetCullFace(RL_CULL_FACE_BACK);
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

#endif // VC_RAYMARCH_SHOCKWAVE_INL
