// ============================================================================
// vc_volumetric_energy_burst.inl — Volumetric Raymarched Energy Burst (Nổ)
// ============================================================================
// Phase-2 anisotropic volumetric detonation VFX for Wuxing's Vulkan/GL HDR
// pipeline:
//   - Default pure-energy plasma detonation (smokeDensity = 0.0f; optional smoke)
//   - Half-resolution RGBA16F volumetric raymarch + crisp full-res composite &
//     analytic shockwave air refraction (4x fewer raymarched pixels)
//   - Half-res linear depth occlusion (no forced full-res R32F depth copy)
//   - Conditional scene snapshot (skipped when refraction is disabled or faded)
//   - Tight volumetric bounding sphere decoupled from outer shockwave radius
//   - Analytic hollow-interior skip, zero-trig swirl & single-call adaptive loop
// Included once by core/composition/visual_composer.c after vc_volumetric_raymarch_shared.inl.
// ============================================================================

#ifndef VC_VOLUMETRIC_ENERGY_BURST_INL
#define VC_VOLUMETRIC_ENERGY_BURST_INL

#define VC_VEB_MAX_INSTANCES 12

typedef struct {
    bool                            active;
    int                             id;
    VFX_VolumetricEnergyBurstConfig config;
    float                           timer;
} VC_VolumetricEnergyBurstInst;

typedef struct {
    bool   tried;
    Shader shader;
    int    locNoiseTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locCenterScale;
    int    locPhaseParams;
    int    locStyleParams;
    int    locBurstParams;
    int    locAnimParams;
    int    locEnvParams;
    int    locSeedParams;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
    int    locColCore;
    int    locColPrimary;
    int    locColSecondary;
    int    locColSmoke;
} VC_VolumetricEnergyBurstShader;

typedef struct {
    bool   tried;
    Shader shader;
    int    locNoiseTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locCenterScale;
    int    locRefractParams;
    int    locEnvParams;
    int    locSeedParams;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
} VC_VolumetricEnergyBurstRefractShader;

typedef struct {
    bool   tried;
    Shader shader;
    int    locVolTex;
    int    locEnvParams;
} VC_VolumetricEnergyBurstCompositeShader;

static VC_VolumetricEnergyBurstInst            s_vebInstances[VC_VEB_MAX_INSTANCES];
static VC_VolumetricEnergyBurstShader          s_vebSh = { 0 };
static VC_VolumetricEnergyBurstRefractShader   s_vebRefractSh = { 0 };
static VC_VolumetricEnergyBurstCompositeShader s_vebCompSh = { 0 };
static VFX_VolumetricEnergyBurstConfig         s_liveVolEnergyBurstConfig;
static bool                                    s_vebLiveInit = false;
static int                                     s_vebNextId = 1;
static int                                     s_vebActiveCount = 0;

// Half-resolution offscreen premultiplied RGBA16F volume target (lazily allocated)
static RenderTexture2D s_vebHalfRT = { 0 };
static int             s_vebHalfW = 0;
static int             s_vebHalfH = 0;
static bool            s_vebHalfAllocFailed = false;
static bool            s_vebPreparedThisFrame = false;
static int             s_vebPreparedCount = 0;
static Vector3         s_vebMergedMin = { 0 };
static Vector3         s_vebMergedMax = { 0 };

static inline float VEB_Smoothstep(float edge0, float edge1, float x)
{
    float u = Clamp((x - edge0) / fmaxf(edge1 - edge0, 1e-5f), 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

static inline float VEB_ComputeShockStrength(float t, float refrStrength)
{
    if (refrStrength <= 0.005f || t >= 0.92f) return 0.0f;
    float fade = 1.0f - VEB_Smoothstep(0.72f, 1.0f, t);
    return 0.075f * expf(-t * 2.8f) * fade * refrStrength;
}

static inline bool VEB_InstanceVolumeVisible(const VFX_VolumetricEnergyBurstConfig *cfg, float t)
{
    if (cfg->smokeDensity > 0.001f) return true;
    // Pure plasma + equatorial shock ring both reach zero by t = 0.945
    return (t < 0.945f);
}

static inline void VEB_ComputePhaseMetrics(const VFX_VolumetricEnergyBurstConfig *cfg, float t,
                                           float *outBlastR, float *outShellThick,
                                           float *outInvShellDenom, float *outBurstIntensity,
                                           float *outRingR, float *outCorePower,
                                           float *outSwirlAngle, float *outVolRadius,
                                           float *outShockR, float *outShockStrength)
{
    float blastR         = 0.24f + 2.25f * powf(t, 0.50f);
    float shellThick     = 0.24f + 0.70f * powf(t, 0.72f);
    float invShellDenom  = 1.0f / fmaxf(0.04f, shellThick * shellThick * 0.42f);
    float burstIntensity = 1.70f * expf(-t * 3.5f) + 0.10f * (1.0f - t);
    float ringR          = 0.28f + 2.95f * powf(t, 0.54f);
    float corePower      = 1.65f * expf(-t * 3.6f) + 0.10f * (1.0f - t);
    float swirlAngle     = 0.35f + 1.25f * fmaxf(0.0f, (t - 0.32f) / 0.68f);
    float maxRadius      = fminf(4.95f, fmaxf(1.35f, blastR * 1.68f + 1.15f * cfg->turbulence));
    float shockR         = 0.45f + 3.85f * sqrtf(t);
    float shockStrength  = VEB_ComputeShockStrength(t, cfg->refractionStrength);

    bool hasSmoke    = (cfg->smokeDensity > 0.001f);
    bool plasmaAlive = (t < 0.87f);
    bool ringAlive   = (t < 0.945f);
    float pGrow      = fminf(1.0f, t * 1.65f);
    float plasmaLife = 1.0f - VEB_Smoothstep(0.36f, 0.86f, t);

    float shellReach = 0.0f;
    if (hasSmoke || plasmaAlive) {
        float lobeOuter = blastR * (0.80f + 0.38f * cfg->turbulence);
        float shellOuter = lobeOuter + shellThick * (hasSmoke ? 1.85f : 1.40f) + 0.32f;
        float jetFade = hasSmoke ? 1.0f : (0.45f + 0.55f * sqrtf(fmaxf(plasmaLife, 0.0f)));
        float jetOuter = plasmaAlive
            ? (lobeOuter + 0.70f * (0.95f + 1.55f * pGrow) * cfg->turbulence * 1.79f * jetFade + 0.24f)
            : 0.0f;
        shellReach = fmaxf(shellOuter, jetOuter);
    }
    float ringReach = ringAlive
        ? (ringR + 0.45f * cfg->turbulence + (0.14f + 0.24f * t) * 2.25f)
        : 0.0f;
    float volRadius = fminf(maxRadius, fmaxf(0.85f, fmaxf(shellReach, ringReach)));

    *outBlastR         = blastR;
    *outShellThick     = shellThick;
    *outInvShellDenom  = invShellDenom;
    *outBurstIntensity = burstIntensity;
    *outRingR          = ringR;
    *outCorePower      = corePower;
    *outSwirlAngle     = swirlAngle;
    *outVolRadius      = volRadius;
    *outShockR         = shockR;
    *outShockStrength  = shockStrength;
}

static bool VEB_AnyNeedsRefraction(void)
{
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
        if (!inst->active) continue;
        float dur = fmaxf(inst->config.duration, 0.35f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        if (fabsf(VEB_ComputeShockStrength(t, inst->config.refractionStrength)) > 0.002f) {
            return true;
        }
    }
    return false;
}

static bool VEB_AnyVisible(void)
{
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
        if (!inst->active) continue;
        float dur = fmaxf(inst->config.duration, 0.35f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        if (VEB_InstanceVolumeVisible(&inst->config, t) ||
            fabsf(VEB_ComputeShockStrength(t, inst->config.refractionStrength)) > 0.002f) {
            return true;
        }
    }
    return false;
}

VFX_VolumetricEnergyBurstConfig VFX_VolumetricEnergyBurst_DefaultConfig(void)
{
    return (VFX_VolumetricEnergyBurstConfig){
        .position           = { 0.0f, 1.35f, 0.0f },
        .palette            = VFX_VOL_ENERGY_PALETTE_FIRE_THUNDER,
        .scale              = 0.85f,
        .duration           = 3.15f,
        .exposure           = 0.90f,
        .smokeDensity       = 0.0f,
        .turbulence         = 1.25f,
        .refractionStrength = 1.00f,
        .maxSteps           = 32,
        .adaptiveStep       = true,
        .enableLight        = true,
        .seed               = 0u
    };
}

VFX_VolumetricEnergyBurstConfig *VFX_VolumetricEnergyBurst_GetLiveConfig(void)
{
    if (!s_vebLiveInit) {
        s_liveVolEnergyBurstConfig = VFX_VolumetricEnergyBurst_DefaultConfig();
        s_vebLiveInit = true;
    }
    return &s_liveVolEnergyBurstConfig;
}

int VFX_VolumetricEnergyBurst_GetParams(VFX_VolumetricEnergyBurstConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Palette", .group = "Energy Burst", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->palette,
        .minInt = 0, .maxInt = VFX_VOL_ENERGY_PALETTE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vrPaletteNames, .enumCount = VFX_VOL_ENERGY_PALETTE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Scale", .group = "Energy Burst", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->scale, .minFloat = 0.35f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Duration", .group = "Energy Burst", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->duration, .minFloat = 0.80f, .maxFloat = 6.00f, .stepFloat = 0.10f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Exposure", .group = "Energy Burst", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->exposure, .minFloat = 0.30f, .maxFloat = 1.80f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Smoke Density", .group = "Energy Burst", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->smokeDensity, .minFloat = 0.00f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Turbulence", .group = "Energy Burst", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->turbulence, .minFloat = 0.30f, .maxFloat = 2.20f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Refraction", .group = "Energy Burst", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->refractionStrength, .minFloat = 0.00f, .maxFloat = 1.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Max Steps", .group = "Energy Burst", .type = VFX_PARAM_INT,
        .valPtr = (void *)&cfg->maxSteps, .minInt = 16, .maxInt = 72, .stepFloat = 2.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Adaptive Step", .group = "Energy Burst", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->adaptiveStep
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Dynamic Light", .group = "Energy Burst", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->enableLight
    };
    return n;
}

static void VolumetricEnergyBurst_EnsureShader(void)
{
    if (!s_vebSh.tried) {
        s_vebSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/volumetric_energy_burst.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_vebSh.shader          = sh;
            s_vebSh.locNoiseTex     = GetShaderLocation(sh, "texture0");
            s_vebSh.locSceneTex     = GetShaderLocation(sh, "u_sceneTex");
            s_vebSh.locDepthTex     = GetShaderLocation(sh, "u_depthTex");
            s_vebSh.locCenterScale  = GetShaderLocation(sh, "u_centerScale");
            s_vebSh.locPhaseParams  = GetShaderLocation(sh, "u_phaseParams");
            s_vebSh.locStyleParams  = GetShaderLocation(sh, "u_styleParams");
            s_vebSh.locBurstParams  = GetShaderLocation(sh, "u_burstParams");
            s_vebSh.locAnimParams   = GetShaderLocation(sh, "u_animParams");
            s_vebSh.locEnvParams    = GetShaderLocation(sh, "u_envParams");
            s_vebSh.locSeedParams   = GetShaderLocation(sh, "u_seedParams");
            s_vebSh.locCamPos       = GetShaderLocation(sh, "u_camPos");
            s_vebSh.locCamR         = GetShaderLocation(sh, "u_camR");
            s_vebSh.locCamU         = GetShaderLocation(sh, "u_camU");
            s_vebSh.locCamF         = GetShaderLocation(sh, "u_camF");
            s_vebSh.locColCore      = GetShaderLocation(sh, "u_colCore");
            s_vebSh.locColPrimary   = GetShaderLocation(sh, "u_colPrimary");
            s_vebSh.locColSecondary = GetShaderLocation(sh, "u_colSecondary");
            s_vebSh.locColSmoke     = GetShaderLocation(sh, "u_colSmoke");
        }
    }

    if (!s_vebRefractSh.tried) {
        s_vebRefractSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/volumetric_energy_burst_refract.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_vebRefractSh.shader           = sh;
            s_vebRefractSh.locNoiseTex      = GetShaderLocation(sh, "texture0");
            s_vebRefractSh.locSceneTex      = GetShaderLocation(sh, "u_sceneTex");
            s_vebRefractSh.locDepthTex      = GetShaderLocation(sh, "u_depthTex");
            s_vebRefractSh.locCenterScale   = GetShaderLocation(sh, "u_centerScale");
            s_vebRefractSh.locRefractParams = GetShaderLocation(sh, "u_refractParams");
            s_vebRefractSh.locEnvParams     = GetShaderLocation(sh, "u_envParams");
            s_vebRefractSh.locSeedParams    = GetShaderLocation(sh, "u_seedParams");
            s_vebRefractSh.locCamPos        = GetShaderLocation(sh, "u_camPos");
            s_vebRefractSh.locCamR          = GetShaderLocation(sh, "u_camR");
            s_vebRefractSh.locCamU          = GetShaderLocation(sh, "u_camU");
            s_vebRefractSh.locCamF          = GetShaderLocation(sh, "u_camF");
        }
    }

    if (!s_vebCompSh.tried) {
        s_vebCompSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/volumetric_energy_burst_composite.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_vebCompSh.shader       = sh;
            s_vebCompSh.locVolTex    = GetShaderLocation(sh, "texture0");
            s_vebCompSh.locEnvParams = GetShaderLocation(sh, "u_envParams");
        }
    }
}

static bool VolumetricEnergyBurst_EnsureHalfTarget(int sceneW, int sceneH)
{
    int halfW = (sceneW + 1) / 2;
    int halfH = (sceneH + 1) / 2;
    if (halfW < 16 || halfH < 16) return false;
    if (s_vebHalfRT.id != 0 && s_vebHalfW == halfW && s_vebHalfH == halfH) return true;
    if (s_vebHalfAllocFailed && s_vebHalfW == halfW && s_vebHalfH == halfH) return false;

    if (s_vebHalfRT.id != 0) {
        UnloadRenderTexture(s_vebHalfRT);
        s_vebHalfRT = (RenderTexture2D){ 0 };
    }
    s_vebHalfW = halfW;
    s_vebHalfH = halfH;
    s_vebHalfRT = SceneTargets_CreatePostColorTarget(halfW, halfH, true);
    if (s_vebHalfRT.id == 0 || s_vebHalfRT.texture.id == 0) {
        s_vebHalfAllocFailed = true;
        s_vebHalfRT = (RenderTexture2D){ 0 };
        return false;
    }
    s_vebHalfAllocFailed = false;
    SetTextureFilter(s_vebHalfRT.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_vebHalfRT.texture, TEXTURE_WRAP_CLAMP);
    return true;
}

static int VEB_ResolveStepCount(int requestedSteps, float t, bool hasSmoke)
{
    int steps = requestedSteps;
    if (steps < 16) steps = 16;
    if (steps > 72) steps = 72;
    GfxQuality tier = GfxQuality_Get();
    if (tier == GFX_LOW && steps > 20) steps = 20;
    else if (tier == GFX_MED && steps > 24) steps = 24;
    // Gently taper steps in late cooling fade when no smoke is present (soft low-freq wisps)
    if (!hasSmoke && t > 0.62f && steps > 20) {
        float fadeT = Clamp((t - 0.62f) / 0.28f, 0.0f, 1.0f);
        int reduced = (int)floorf((float)steps * (1.0f - 0.25f * fadeT) + 0.5f);
        if (reduced < 18) reduced = 18;
        steps = reduced;
    }
    return steps;
}

int VFX_ComposeVolumetricEnergyBurst(const VFX_VolumetricEnergyBurstConfig *config)
{
    VFX_VolumetricEnergyBurstConfig cfg = config ? *config : VFX_VolumetricEnergyBurst_DefaultConfig();
    cfg.scale              = Clamp(cfg.scale, 0.20f, 4.0f);
    cfg.duration           = Clamp(cfg.duration, 0.35f, 12.0f);
    cfg.exposure           = Clamp(cfg.exposure, 0.20f, 2.50f);
    cfg.smokeDensity       = Clamp(cfg.smokeDensity, 0.0f, 3.00f);
    cfg.turbulence         = Clamp(cfg.turbulence, 0.20f, 2.50f);
    cfg.refractionStrength = Clamp(cfg.refractionStrength, 0.0f, 2.0f);
    if (cfg.maxSteps < 16) cfg.maxSteps = 32;
    if (cfg.maxSteps > 72) cfg.maxSteps = 72;

    int slot = -1;
    float oldestTimer = -1.0f;
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        if (!s_vebInstances[i].active) {
            slot = i;
            break;
        }
        if (s_vebInstances[i].timer > oldestTimer) {
            oldestTimer = s_vebInstances[i].timer;
            slot = i;
        }
    }
    if (slot < 0) slot = 0;

    VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[slot];
    inst->active = true;
    inst->id     = s_vebNextId++;
    if (s_vebNextId <= 0) s_vebNextId = 1;
    inst->config = cfg;
    inst->timer  = 0.0f;

    int alive = 0;
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        if (s_vebInstances[i].active) alive++;
    }
    s_vebActiveCount = alive;
    SceneTargets_RequestDepth();
    if (VEB_AnyNeedsRefraction()) {
        SceneTargets_RequestSceneSnapshot();
    }
    return inst->id;
}

int VFX_ComposeVolumetricEnergyBurstSimple(Vector3 center, VC_MaterialId mat, float scale, float duration)
{
    VFX_VolumetricEnergyBurstConfig cfg = VFX_VolumetricEnergyBurst_DefaultConfig();
    cfg.position = center;
    cfg.palette  = VFX_VolumetricEnergyPalette_FromMaterial(mat);
    cfg.scale    = (scale > 0.05f) ? scale : cfg.scale;
    cfg.duration = (duration > 0.1f) ? duration : cfg.duration;
    return VFX_ComposeVolumetricEnergyBurst(&cfg);
}

void VFX_KillVolumetricEnergyBurst(int handle)
{
    if (handle <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        if (s_vebInstances[i].active && s_vebInstances[i].id == handle) {
            s_vebInstances[i].active = false;
        }
        if (s_vebInstances[i].active) alive++;
    }
    s_vebActiveCount = alive;
}

void VFX_VolumetricEnergyBurst_KillAll(void)
{
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        s_vebInstances[i].active = false;
    }
    s_vebActiveCount = 0;
    s_vebPreparedThisFrame = false;
    s_vebPreparedCount = 0;
}

int VC_VolumetricEnergyBurst_GetActiveCount(void)
{
    return s_vebActiveCount;
}

void VC_VolumetricEnergyBurst_Unload(void)
{
    if (s_vebHalfRT.id != 0) {
        UnloadRenderTexture(s_vebHalfRT);
        s_vebHalfRT = (RenderTexture2D){ 0 };
    }
    s_vebHalfW = 0;
    s_vebHalfH = 0;
    s_vebHalfAllocFailed = false;
    s_vebPreparedThisFrame = false;
    s_vebPreparedCount = 0;
}

void VC_VolumetricEnergyBurst_Update(float dt)
{
    if (s_vebActiveCount <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
        if (!inst->active) continue;
        inst->timer += dt;
        float dur = fmaxf(inst->config.duration, 0.35f);
        if (inst->timer >= dur) {
            inst->active = false;
            continue;
        }
        if (inst->config.enableLight) {
            float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
            float intensity = 1.70f * expf(-t * 3.5f) + 0.10f * (1.0f - t);
            if (intensity > 0.12f) {
                VR_PaletteColors pal = VR_GetPalette(inst->config.palette);
                VFXLight_Spawn(inst->config.position, pal.lightColor,
                               inst->config.scale * (2.8f + 3.2f * sqrtf(t)),
                               0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
            }
        }
        alive++;
    }
    s_vebActiveCount = alive;
    if (alive > 0 && VEB_AnyVisible()) {
        SceneTargets_RequestDepth();
        if (VEB_AnyNeedsRefraction()) {
            SceneTargets_RequestSceneSnapshot();
        }
    }
}

void VC_VolumetricEnergyBurst_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_vebActiveCount <= 0 || !VEB_AnyVisible()) return;
    SceneTargets_RequestDepth();
    if (VEB_AnyNeedsRefraction()) {
        SceneTargets_RequestSceneSnapshot();
    }
}

bool VC_VolumetricEnergyBurst_HasPrepared(void)
{
    return s_vebPreparedThisFrame && s_vebPreparedCount > 0;
}

// Half-resolution offscreen volumetric raymarch pass (2D time, outside 3D pass).
// Renders all visible bursts back-to-front into s_vebHalfRT (RGBA16F premultiplied)
// at half scene resolution (4x fewer pixels), matching half-res linear depth 1:1.
void VC_VolumetricEnergyBurst_Prepare(Camera3D cam)
{
    s_vebPreparedThisFrame = false;
    s_vebPreparedCount = 0;
    if (s_vebActiveCount <= 0) return;

    int sceneW = SceneTargets_GetWidth();
    int sceneH = SceneTargets_GetHeight();
    if (sceneW < 1) sceneW = GetScreenWidth();
    if (sceneH < 1) sceneH = GetScreenHeight();

    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    VolumetricEnergyBurst_EnsureShader();
    if (s_vebSh.shader.id == 0 || s_vebCompSh.shader.id == 0 || noiseTex.id == 0) return;

    // Collect visible volume instances and sort back-to-front by camera distance
    int   order[VC_VEB_MAX_INSTANCES];
    float distSq[VC_VEB_MAX_INSTANCES];
    int   visCount = 0;
    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
        if (!inst->active) continue;
        float dur = fmaxf(inst->config.duration, 0.35f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        if (!VEB_InstanceVolumeVisible(&inst->config, t)) continue;
        order[visCount]  = i;
        distSq[visCount] = Vector3DistanceSqr(cam.position, inst->config.position);
        visCount++;
    }
    if (visCount <= 0) return;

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

    if (!VolumetricEnergyBurst_EnsureHalfTarget(sceneW, sceneH)) return;

    Vector3 camR, camU, camF;
    VR_ComputeCameraBasis(cam, &camR, &camU, &camF);

    // Prefer scene snapshot if already captured; otherwise use 80x45 post-scene bgLuma (zero extra pass)
    Texture2D bgTex = SceneTargets_GetSceneSnapshotTexture();
    if (bgTex.id == 0) bgTex = SceneTargets_GetPostBackgroundLuma();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasBg    = (bgTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;
    float frameIdx = (float)(s_vrFrameCounter++ & 0x3FFFu);

    // Match the exact scene 3D camera projection (including TAA jitter)
    Matrix matView = MatrixLookAt(cam.position, cam.target, cam.up);
    Matrix matProj = MatrixIdentity();
    bool hasExactProj = false;
    SceneDepthCamera dc;
    if (SceneTargets_GetCurrentDepthCamera(&dc) && dc.hasViewProjection) {
        matProj = MatrixMultiply(MatrixInvert(matView), dc.viewProjection);
        hasExactProj = true;
    }

    BeginTextureMode(s_vebHalfRT);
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
    BeginShaderMode(s_vebSh.shader);

    if (s_vebSh.locNoiseTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locNoiseTex, noiseTex);
    if (s_vebSh.locSceneTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locSceneTex, (hasBg > 0.5f) ? bgTex : noiseTex);
    if (s_vebSh.locDepthTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_vebSh.locCamPos >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamR >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamU >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamF >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasBg, (float)s_vebHalfW, (float)s_vebHalfH, hasDepth };
    if (s_vebSh.locEnvParams >= 0) SetShaderValue(s_vebSh.shader, s_vebSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    bool firstBox = true;
    for (int k = 0; k < visCount; k++) {
        const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[order[k]];
        const VFX_VolumetricEnergyBurstConfig *cfg = &inst->config;
        float dur = fmaxf(cfg->duration, 0.35f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);

        float blastR, shellThick, invShellDenom, burstIntensity, ringR, corePower, swirlAngle;
        float volRadius, shockR, shockStrength;
        VEB_ComputePhaseMetrics(cfg, t, &blastR, &shellThick, &invShellDenom, &burstIntensity,
                                &ringR, &corePower, &swirlAngle, &volRadius, &shockR, &shockStrength);

        int steps = VEB_ResolveStepCount(cfg->maxSteps, t, cfg->smokeDensity > 0.001f);
        VR_PaletteColors pal = VR_GetPalette(cfg->palette);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float centerScale[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
        float phaseParams[4] = { t, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4] = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, 0.0f };
        float burstParams[4] = { blastR, shellThick, invShellDenom, burstIntensity };
        float animParams[4]  = { ringR, corePower, swirlAngle, volRadius };
        float seedParams[4]  = { seedOff.x, seedOff.y, seedOff.z, 0.0f }; // w=0: pure half-res volume

        if (s_vebSh.locCenterScale >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locCenterScale,  centerScale,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locPhaseParams >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locPhaseParams,  phaseParams,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locStyleParams >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locStyleParams,  styleParams,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locBurstParams >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locBurstParams,  burstParams,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locAnimParams >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locAnimParams,   animParams,     SHADER_UNIFORM_VEC4);
        if (s_vebSh.locSeedParams >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locSeedParams,   seedParams,     SHADER_UNIFORM_VEC4);
        if (s_vebSh.locColCore >= 0)      SetShaderValue(s_vebSh.shader, s_vebSh.locColCore,      &pal.core,      SHADER_UNIFORM_VEC3);
        if (s_vebSh.locColPrimary >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locColPrimary,   &pal.primary,   SHADER_UNIFORM_VEC3);
        if (s_vebSh.locColSecondary >= 0) SetShaderValue(s_vebSh.shader, s_vebSh.locColSecondary, &pal.secondary, SHADER_UNIFORM_VEC3);
        if (s_vebSh.locColSmoke >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locColSmoke,     &pal.smoke,     SHADER_UNIFORM_VEC3);

        float halfExt = volRadius * cfg->scale * 1.06f;
        rlSetTexture(noiseTex.id);
        VR_EmitBoundingCube(cfg->position, halfExt);
        rlDrawRenderBatchActive();

        // Pad composite box slightly (~2 half-res texels) for bilinear filter footprint
        float compExt = halfExt * 1.04f + 0.12f;
        Vector3 bmin = { cfg->position.x - compExt, cfg->position.y - compExt, cfg->position.z - compExt };
        Vector3 bmax = { cfg->position.x + compExt, cfg->position.y + compExt, cfg->position.z + compExt };
        if (firstBox) {
            s_vebMergedMin = bmin;
            s_vebMergedMax = bmax;
            firstBox = false;
        } else {
            s_vebMergedMin.x = fminf(s_vebMergedMin.x, bmin.x);
            s_vebMergedMin.y = fminf(s_vebMergedMin.y, bmin.y);
            s_vebMergedMin.z = fminf(s_vebMergedMin.z, bmin.z);
            s_vebMergedMax.x = fmaxf(s_vebMergedMax.x, bmax.x);
            s_vebMergedMax.y = fmaxf(s_vebMergedMax.y, bmax.y);
            s_vebMergedMax.z = fmaxf(s_vebMergedMax.z, bmax.z);
        }
        s_vebPreparedCount++;
    }

    rlSetTexture(0);
    EndShaderMode();
    EndBlendMode();
    rlSetCullFace(RL_CULL_FACE_BACK);
    rlEnableDepthMask();
    rlEnableBackfaceCulling();

    // Unwind shared matrix stack in exact reverse push order
    rlDrawRenderBatchActive();
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    rlLoadIdentity();
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlDisableDepthTest();

    EndTextureMode();
    s_vebPreparedThisFrame = (s_vebPreparedCount > 0);
}

void VC_VolumetricEnergyBurst_DrawRefraction(Camera3D cam)
{
    if (s_vebActiveCount <= 0) return;
    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    VolumetricEnergyBurst_EnsureShader();
    if (s_vebSh.shader.id == 0 || noiseTex.id == 0) return;

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasScene = (sceneTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;

    float sceneResX = (float)SceneTargets_GetWidth();
    float sceneResY = (float)SceneTargets_GetHeight();
    if (sceneResX < 1.0f) sceneResX = (float)GetScreenWidth();
    if (sceneResY < 1.0f) sceneResY = (float)GetScreenHeight();

    bool useHalfComposite = s_vebPreparedThisFrame && s_vebPreparedCount > 0 &&
                            s_vebHalfRT.id != 0 && s_vebCompSh.shader.id != 0;
    s_vebPreparedThisFrame = false;

    if (useHalfComposite) {
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
        if (!scope.active) return;

        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
        rlSetCullFace(RL_CULL_FACE_FRONT);
        rlDisableDepthTest();
        rlDisableDepthMask();

        // Pass A: Full-resolution analytic shockwave air refraction (zero raymarch loop)
        if (hasScene > 0.5f && s_vebRefractSh.shader.id != 0 && VEB_AnyNeedsRefraction()) {
            Vector3 camR, camU, camF;
            VR_ComputeCameraBasis(cam, &camR, &camU, &camF);
            float envParams[4] = { 1.0f, sceneResX, sceneResY, hasDepth };

            BeginShaderMode(s_vebRefractSh.shader);
            if (s_vebRefractSh.locNoiseTex >= 0) SetShaderValueTexture(s_vebRefractSh.shader, s_vebRefractSh.locNoiseTex, noiseTex);
            if (s_vebRefractSh.locSceneTex >= 0) SetShaderValueTexture(s_vebRefractSh.shader, s_vebRefractSh.locSceneTex, sceneTex);
            if (s_vebRefractSh.locDepthTex >= 0) SetShaderValueTexture(s_vebRefractSh.shader, s_vebRefractSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
            if (s_vebRefractSh.locCamPos >= 0)   SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
            if (s_vebRefractSh.locCamR >= 0)     SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
            if (s_vebRefractSh.locCamU >= 0)     SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
            if (s_vebRefractSh.locCamF >= 0)     SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);
            if (s_vebRefractSh.locEnvParams >= 0) SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

            for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
                const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
                if (!inst->active) continue;
                const VFX_VolumetricEnergyBurstConfig *cfg = &inst->config;
                float dur = fmaxf(cfg->duration, 0.35f);
                float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
                float shockStrength = VEB_ComputeShockStrength(t, cfg->refractionStrength);
                if (fabsf(shockStrength) <= 0.002f) continue;

                float shockR = 0.45f + 3.85f * sqrtf(t);
                Vector3 seedOff = VR_SeedOffset(cfg->seed);
                float centerScale[4]   = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
                float refractParams[4] = { t, shockR, shockStrength, 0.0f };
                float seedParams[4]    = { seedOff.x, seedOff.y, seedOff.z, 0.0f };

                if (s_vebRefractSh.locCenterScale >= 0)   SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locCenterScale,   centerScale,   SHADER_UNIFORM_VEC4);
                if (s_vebRefractSh.locRefractParams >= 0) SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locRefractParams, refractParams, SHADER_UNIFORM_VEC4);
                if (s_vebRefractSh.locSeedParams >= 0)    SetShaderValue(s_vebRefractSh.shader, s_vebRefractSh.locSeedParams,    seedParams,    SHADER_UNIFORM_VEC4);

                rlSetTexture(noiseTex.id);
                VR_EmitBoundingCube(cfg->position, shockR * cfg->scale * 1.06f);
                rlDrawRenderBatchActive();
            }

            rlSetTexture(0);
            EndShaderMode();
        }

        // Pass B: Single merged-AABB bilinear upsample of the half-res premultiplied volume
        {
            float envParams[4] = { 0.0f, sceneResX, sceneResY, 0.0f };
            BeginShaderMode(s_vebCompSh.shader);
            if (s_vebCompSh.locVolTex >= 0)    SetShaderValueTexture(s_vebCompSh.shader, s_vebCompSh.locVolTex, s_vebHalfRT.texture);
            if (s_vebCompSh.locEnvParams >= 0) SetShaderValue(s_vebCompSh.shader, s_vebCompSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

            rlSetTexture(s_vebHalfRT.texture.id);
            VR_EmitBoundingBox(s_vebMergedMin, s_vebMergedMax);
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

    // Fallback direct full-resolution path (used only if Prepare was not run or half-RT alloc failed)
    if (!VEB_AnyVisible()) return;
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
    BeginShaderMode(s_vebSh.shader);

    if (s_vebSh.locNoiseTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locNoiseTex, noiseTex);
    if (s_vebSh.locSceneTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locSceneTex, (hasBg > 0.5f) ? bgTex : noiseTex);
    if (s_vebSh.locDepthTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_vebSh.locCamPos >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamR >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamU >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamF >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasBg, sceneResX, sceneResY, hasDepth };
    if (s_vebSh.locEnvParams >= 0) SetShaderValue(s_vebSh.shader, s_vebSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
        if (!inst->active) continue;

        const VFX_VolumetricEnergyBurstConfig *cfg = &inst->config;
        float dur = fmaxf(cfg->duration, 0.35f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
        if (!VEB_InstanceVolumeVisible(cfg, t) &&
            fabsf(VEB_ComputeShockStrength(t, cfg->refractionStrength)) <= 0.002f) {
            continue;
        }

        float blastR, shellThick, invShellDenom, burstIntensity, ringR, corePower, swirlAngle;
        float volRadius, shockR, shockStrength;
        VEB_ComputePhaseMetrics(cfg, t, &blastR, &shellThick, &invShellDenom, &burstIntensity,
                                &ringR, &corePower, &swirlAngle, &volRadius, &shockR, &shockStrength);

        int steps = VEB_ResolveStepCount(cfg->maxSteps, t, cfg->smokeDensity > 0.001f);
        VR_PaletteColors pal = VR_GetPalette(cfg->palette);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float refrUse = (hasScene > 0.5f) ? cfg->refractionStrength : 0.0f;
        float boundR  = (fabsf(shockStrength) > 0.002f && hasScene > 0.5f) ? fmaxf(volRadius, shockR) : volRadius;

        float centerScale[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
        float phaseParams[4] = { t, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4] = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, refrUse };
        float burstParams[4] = { blastR, shellThick, invShellDenom, burstIntensity };
        float animParams[4]  = { ringR, corePower, swirlAngle, volRadius };
        float seedParams[4]  = { seedOff.x, seedOff.y, seedOff.z, (hasScene > 0.5f) ? 1.0f : 0.0f };

        if (s_vebSh.locCenterScale >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locCenterScale,  centerScale,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locPhaseParams >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locPhaseParams,  phaseParams,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locStyleParams >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locStyleParams,  styleParams,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locBurstParams >= 0)  SetShaderValue(s_vebSh.shader, s_vebSh.locBurstParams,  burstParams,    SHADER_UNIFORM_VEC4);
        if (s_vebSh.locAnimParams >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locAnimParams,   animParams,     SHADER_UNIFORM_VEC4);
        if (s_vebSh.locSeedParams >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locSeedParams,   seedParams,     SHADER_UNIFORM_VEC4);
        if (s_vebSh.locColCore >= 0)      SetShaderValue(s_vebSh.shader, s_vebSh.locColCore,      &pal.core,      SHADER_UNIFORM_VEC3);
        if (s_vebSh.locColPrimary >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locColPrimary,   &pal.primary,   SHADER_UNIFORM_VEC3);
        if (s_vebSh.locColSecondary >= 0) SetShaderValue(s_vebSh.shader, s_vebSh.locColSecondary, &pal.secondary, SHADER_UNIFORM_VEC3);
        if (s_vebSh.locColSmoke >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locColSmoke,     &pal.smoke,     SHADER_UNIFORM_VEC3);

        rlSetTexture(noiseTex.id);
        VR_EmitBoundingCube(cfg->position, boundR * cfg->scale * 1.06f);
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

#endif // VC_VOLUMETRIC_ENERGY_BURST_INL
