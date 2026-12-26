// ============================================================================
// vc_volumetric_qi_charge.inl — Volumetric Raymarched Qi Charge (Tụ Khí)
// ============================================================================
// Phase-1 volumetric implosion / spiral energy gathering VFX ported from the
// WebGL2 volumetric raymarching reference into Wuxing's Vulkan/GL HDR pipeline:
//   - Violent 3D dual-axis spiral vortex pulling qi inward toward singularity
//   - Asymmetric dark swirling mist arms with radial self-shadowing
//   - Jagged inward ridged plasma tendrils & tilted equatorial accretion disc
//   - Compressing unstable focal core + pre-detonation compression pulse
//   - Inward gravitational lensing refraction over real 3D scene snapshot
//   - Tight shrinking bounding sphere, linear depth occlusion & dynamic VFXLight
// Included once by core/composition/visual_composer.c after vc_volumetric_raymarch_shared.inl.
// ============================================================================

#ifndef VC_VOLUMETRIC_QI_CHARGE_INL
#define VC_VOLUMETRIC_QI_CHARGE_INL

#define VC_VQC_MAX_INSTANCES 12

typedef struct {
    bool                       active;
    int                        id;
    VFX_VolumetricQiChargeConfig config;
    float                      timer;
} VC_VolumetricQiChargeInst;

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
} VC_VolumetricQiChargeShader;

static VC_VolumetricQiChargeInst   s_vqcInstances[VC_VQC_MAX_INSTANCES];
static VC_VolumetricQiChargeShader s_vqcSh = { 0 };
static VFX_VolumetricQiChargeConfig s_liveVolQiChargeConfig;
static bool                        s_vqcLiveInit = false;
static int                         s_vqcNextId = 1;
static int                         s_vqcActiveCount = 0;

VFX_VolumetricQiChargeConfig VFX_VolumetricQiCharge_DefaultConfig(void)
{
    return (VFX_VolumetricQiChargeConfig){
        .position           = { 0.0f, 1.35f, 0.0f },
        .palette            = VFX_VOL_ENERGY_PALETTE_FIRE_THUNDER,
        .scale              = 0.85f,
        .duration           = 1.55f,
        .exposure           = 0.92f,
        .smokeDensity       = 1.15f,
        .turbulence         = 1.25f,
        .refractionStrength = 1.00f,
        .maxSteps           = 40,
        .adaptiveStep       = true,
        .looping            = false,
        .enableLight        = true,
        .seed               = 0u
    };
}

VFX_VolumetricQiChargeConfig *VFX_VolumetricQiCharge_GetLiveConfig(void)
{
    if (!s_vqcLiveInit) {
        s_liveVolQiChargeConfig = VFX_VolumetricQiCharge_DefaultConfig();
        s_vqcLiveInit = true;
    }
    return &s_liveVolQiChargeConfig;
}

int VFX_VolumetricQiCharge_GetParams(VFX_VolumetricQiChargeConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Palette", .group = "Qi Charge", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->palette,
        .minInt = 0, .maxInt = VFX_VOL_ENERGY_PALETTE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vrPaletteNames, .enumCount = VFX_VOL_ENERGY_PALETTE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Scale", .group = "Qi Charge", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->scale, .minFloat = 0.35f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Duration", .group = "Qi Charge", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->duration, .minFloat = 0.50f, .maxFloat = 4.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Exposure", .group = "Qi Charge", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->exposure, .minFloat = 0.30f, .maxFloat = 1.80f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Smoke Density", .group = "Qi Charge", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->smokeDensity, .minFloat = 0.20f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Turbulence", .group = "Qi Charge", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->turbulence, .minFloat = 0.30f, .maxFloat = 2.20f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Refraction", .group = "Qi Charge", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->refractionStrength, .minFloat = 0.00f, .maxFloat = 1.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Max Steps", .group = "Qi Charge", .type = VFX_PARAM_INT,
        .valPtr = (void *)&cfg->maxSteps, .minInt = 20, .maxInt = 72, .stepFloat = 2.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Adaptive Step", .group = "Qi Charge", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->adaptiveStep
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Dynamic Light", .group = "Qi Charge", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->enableLight
    };
    return n;
}

static void VolumetricQiCharge_EnsureShader(void)
{
    if (s_vqcSh.tried) return;
    s_vqcSh.tried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                           "core/shaders/volumetric_qi_charge.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return;
    s_vqcSh.shader          = sh;
    s_vqcSh.locNoiseTex     = GetShaderLocation(sh, "texture0");
    s_vqcSh.locSceneTex     = GetShaderLocation(sh, "u_sceneTex");
    s_vqcSh.locDepthTex     = GetShaderLocation(sh, "u_depthTex");
    s_vqcSh.locCenterScale  = GetShaderLocation(sh, "u_centerScale");
    s_vqcSh.locPhaseParams  = GetShaderLocation(sh, "u_phaseParams");
    s_vqcSh.locStyleParams  = GetShaderLocation(sh, "u_styleParams");
    s_vqcSh.locBurstParams  = GetShaderLocation(sh, "u_burstParams");
    s_vqcSh.locAnimParams   = GetShaderLocation(sh, "u_animParams");
    s_vqcSh.locEnvParams    = GetShaderLocation(sh, "u_envParams");
    s_vqcSh.locSeedParams   = GetShaderLocation(sh, "u_seedParams");
    s_vqcSh.locCamPos       = GetShaderLocation(sh, "u_camPos");
    s_vqcSh.locCamR         = GetShaderLocation(sh, "u_camR");
    s_vqcSh.locCamU         = GetShaderLocation(sh, "u_camU");
    s_vqcSh.locCamF         = GetShaderLocation(sh, "u_camF");
    s_vqcSh.locColCore      = GetShaderLocation(sh, "u_colCore");
    s_vqcSh.locColPrimary   = GetShaderLocation(sh, "u_colPrimary");
    s_vqcSh.locColSecondary = GetShaderLocation(sh, "u_colSecondary");
    s_vqcSh.locColSmoke     = GetShaderLocation(sh, "u_colSmoke");
}

int VFX_ComposeVolumetricQiCharge(const VFX_VolumetricQiChargeConfig *config)
{
    VFX_VolumetricQiChargeConfig cfg = config ? *config : VFX_VolumetricQiCharge_DefaultConfig();
    cfg.scale              = Clamp(cfg.scale, 0.20f, 4.0f);
    cfg.duration           = Clamp(cfg.duration, 0.25f, 12.0f);
    cfg.exposure           = Clamp(cfg.exposure, 0.20f, 2.50f);
    cfg.smokeDensity       = Clamp(cfg.smokeDensity, 0.10f, 3.00f);
    cfg.turbulence         = Clamp(cfg.turbulence, 0.20f, 2.50f);
    cfg.refractionStrength = Clamp(cfg.refractionStrength, 0.0f, 2.0f);
    if (cfg.maxSteps < 16) cfg.maxSteps = 40;
    if (cfg.maxSteps > 72) cfg.maxSteps = 72;

    int slot = -1;
    float oldestTimer = -1.0f;
    for (int i = 0; i < VC_VQC_MAX_INSTANCES; i++) {
        if (!s_vqcInstances[i].active) {
            slot = i;
            break;
        }
        if (s_vqcInstances[i].timer > oldestTimer) {
            oldestTimer = s_vqcInstances[i].timer;
            slot = i;
        }
    }
    if (slot < 0) slot = 0;

    VC_VolumetricQiChargeInst *inst = &s_vqcInstances[slot];
    inst->active = true;
    inst->id     = s_vqcNextId++;
    if (s_vqcNextId <= 0) s_vqcNextId = 1;
    inst->config = cfg;
    inst->timer  = 0.0f;

    int alive = 0;
    for (int i = 0; i < VC_VQC_MAX_INSTANCES; i++) {
        if (s_vqcInstances[i].active) alive++;
    }
    s_vqcActiveCount = alive;
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestDepth();
    SceneTargets_RequestFullResolutionDepth();
    return inst->id;
}

int VFX_ComposeVolumetricQiChargeSimple(Vector3 center, VC_MaterialId mat, float scale, float duration)
{
    VFX_VolumetricQiChargeConfig cfg = VFX_VolumetricQiCharge_DefaultConfig();
    cfg.position = center;
    cfg.palette  = VFX_VolumetricEnergyPalette_FromMaterial(mat);
    cfg.scale    = (scale > 0.05f) ? scale : cfg.scale;
    cfg.duration = (duration > 0.1f) ? duration : cfg.duration;
    return VFX_ComposeVolumetricQiCharge(&cfg);
}

void VFX_KillVolumetricQiCharge(int handle)
{
    if (handle <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VQC_MAX_INSTANCES; i++) {
        if (s_vqcInstances[i].active && s_vqcInstances[i].id == handle) {
            s_vqcInstances[i].active = false;
        }
        if (s_vqcInstances[i].active) alive++;
    }
    s_vqcActiveCount = alive;
}

void VFX_VolumetricQiCharge_KillAll(void)
{
    for (int i = 0; i < VC_VQC_MAX_INSTANCES; i++) {
        s_vqcInstances[i].active = false;
    }
    s_vqcActiveCount = 0;
}

int VC_VolumetricQiCharge_GetActiveCount(void)
{
    return s_vqcActiveCount;
}

void VC_VolumetricQiCharge_Update(float dt)
{
    if (s_vqcActiveCount <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VQC_MAX_INSTANCES; i++) {
        VC_VolumetricQiChargeInst *inst = &s_vqcInstances[i];
        if (!inst->active) continue;
        inst->timer += dt;
        float dur = fmaxf(inst->config.duration, 0.25f);
        if (inst->timer >= dur) {
            if (inst->config.looping) {
                inst->timer = fmodf(inst->timer, dur);
            } else {
                inst->active = false;
                continue;
            }
        }
        if (inst->config.enableLight) {
            float t = Clamp(inst->timer / dur, 0.0f, 1.0f);
            float burstIntensity = 0.20f + 1.05f * t * t;
            VR_PaletteColors pal = VR_GetPalette(inst->config.palette);
            VFXLight_Spawn(inst->config.position, pal.lightColor,
                           inst->config.scale * (2.6f + 1.4f * t),
                           0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
            (void)burstIntensity;
        }
        alive++;
    }
    s_vqcActiveCount = alive;
    if (alive > 0) {
        SceneTargets_RequestSceneSnapshot();
        SceneTargets_RequestDepth();
        SceneTargets_RequestFullResolutionDepth();
    }
}

void VC_VolumetricQiCharge_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_vqcActiveCount <= 0) return;
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestDepth();
    SceneTargets_RequestFullResolutionDepth();
}

void VC_VolumetricQiCharge_DrawRefraction(Camera3D cam)
{
    if (s_vqcActiveCount <= 0) return;
    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    VolumetricQiCharge_EnsureShader();
    if (s_vqcSh.shader.id == 0 || noiseTex.id == 0) return;

    Vector3 camR, camU, camF;
    VR_ComputeCameraBasis(cam, &camR, &camU, &camF);

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasScene = (sceneTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;

    float sceneResX = (float)SceneTargets_GetWidth();
    float sceneResY = (float)SceneTargets_GetHeight();
    if (sceneResX < 1.0f) sceneResX = (float)GetScreenWidth();
    if (sceneResY < 1.0f) sceneResY = (float)GetScreenHeight();

    float frameIdx = (float)(s_vrFrameCounter++ & 0x3FFFu);

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;

    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    rlDisableDepthMask();
    BeginShaderMode(s_vqcSh.shader);

    if (s_vqcSh.locNoiseTex >= 0) SetShaderValueTexture(s_vqcSh.shader, s_vqcSh.locNoiseTex, noiseTex);
    if (s_vqcSh.locSceneTex >= 0) SetShaderValueTexture(s_vqcSh.shader, s_vqcSh.locSceneTex, (hasScene > 0.5f) ? sceneTex : noiseTex);
    if (s_vqcSh.locDepthTex >= 0) SetShaderValueTexture(s_vqcSh.shader, s_vqcSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_vqcSh.locCamPos >= 0)   SetShaderValue(s_vqcSh.shader, s_vqcSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_vqcSh.locCamR >= 0)     SetShaderValue(s_vqcSh.shader, s_vqcSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_vqcSh.locCamU >= 0)     SetShaderValue(s_vqcSh.shader, s_vqcSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_vqcSh.locCamF >= 0)     SetShaderValue(s_vqcSh.shader, s_vqcSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasScene, sceneResX, sceneResY, hasDepth };
    if (s_vqcSh.locEnvParams >= 0) SetShaderValue(s_vqcSh.shader, s_vqcSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    for (int i = 0; i < VC_VQC_MAX_INSTANCES; i++) {
        const VC_VolumetricQiChargeInst *inst = &s_vqcInstances[i];
        if (!inst->active) continue;

        const VFX_VolumetricQiChargeConfig *cfg = &inst->config;
        float dur = fmaxf(cfg->duration, 0.25f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);

        // Exact Phase 1 (Tụ khí) CPU-precomputed curves from WebGL2 reference
        float pullR          = 2.55f * (1.0f - 0.78f * powf(t, 1.35f));
        float burstIntensity = 0.20f + 1.05f * t * t;
        float corePower      = 0.25f + 1.35f * t * t;
        float swirlAngle     = t * 11.5f;
        float maxRadius      = fmaxf(1.15f, pullR * 1.18f + 0.35f * cfg->turbulence);

        int steps = VR_ResolveStepCount(cfg->maxSteps);
        VR_PaletteColors pal = VR_GetPalette(cfg->palette);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float centerScale[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
        float phaseParams[4] = { t, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4] = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, cfg->refractionStrength };
        float burstParams[4] = { pullR, 0.0f, 1.0f, burstIntensity };
        float animParams[4]  = { 0.0f, corePower, swirlAngle, maxRadius };
        float seedParams[4]  = { seedOff.x, seedOff.y, seedOff.z, cfg->looping ? 0.0f : 1.0f };

        if (s_vqcSh.locCenterScale >= 0)  SetShaderValue(s_vqcSh.shader, s_vqcSh.locCenterScale,  centerScale,    SHADER_UNIFORM_VEC4);
        if (s_vqcSh.locPhaseParams >= 0)  SetShaderValue(s_vqcSh.shader, s_vqcSh.locPhaseParams,  phaseParams,    SHADER_UNIFORM_VEC4);
        if (s_vqcSh.locStyleParams >= 0)  SetShaderValue(s_vqcSh.shader, s_vqcSh.locStyleParams,  styleParams,    SHADER_UNIFORM_VEC4);
        if (s_vqcSh.locBurstParams >= 0)  SetShaderValue(s_vqcSh.shader, s_vqcSh.locBurstParams,  burstParams,    SHADER_UNIFORM_VEC4);
        if (s_vqcSh.locAnimParams >= 0)   SetShaderValue(s_vqcSh.shader, s_vqcSh.locAnimParams,   animParams,     SHADER_UNIFORM_VEC4);
        if (s_vqcSh.locSeedParams >= 0)   SetShaderValue(s_vqcSh.shader, s_vqcSh.locSeedParams,   seedParams,     SHADER_UNIFORM_VEC4);
        if (s_vqcSh.locColCore >= 0)      SetShaderValue(s_vqcSh.shader, s_vqcSh.locColCore,      &pal.core,      SHADER_UNIFORM_VEC3);
        if (s_vqcSh.locColPrimary >= 0)   SetShaderValue(s_vqcSh.shader, s_vqcSh.locColPrimary,   &pal.primary,   SHADER_UNIFORM_VEC3);
        if (s_vqcSh.locColSecondary >= 0) SetShaderValue(s_vqcSh.shader, s_vqcSh.locColSecondary, &pal.secondary, SHADER_UNIFORM_VEC3);
        if (s_vqcSh.locColSmoke >= 0)     SetShaderValue(s_vqcSh.shader, s_vqcSh.locColSmoke,     &pal.smoke,     SHADER_UNIFORM_VEC3);

        rlSetTexture(noiseTex.id);
        VR_EmitBoundingCube(cfg->position, maxRadius * cfg->scale * 1.06f);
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

#endif // VC_VOLUMETRIC_QI_CHARGE_INL
