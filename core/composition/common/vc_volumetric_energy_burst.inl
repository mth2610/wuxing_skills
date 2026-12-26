// ============================================================================
// vc_volumetric_energy_burst.inl — Volumetric Raymarched Energy Burst (Nổ)
// ============================================================================
// Phase-2 anisotropic volumetric detonation VFX ported from the WebGL2
// volumetric raymarching reference into Wuxing's Vulkan/GL HDR pipeline:
//   - Hollow interior empty-space skip once ignition ember cools
//   - Vorticity-swirled directional lobes & erupting radial plasma ejecta spikes
//   - 3D domain-warped billowing shell with shredded dark smoke cavities
//   - Torn inner plasma fissures + irregular noise-carved ignition ember core
//   - Shattered turbulent tilted equatorial Mach shockwave ring
//   - Outward turbulent heat-haze shockwave refraction over real 3D scene
//   - Tight expanding bounding sphere, linear depth occlusion & dynamic VFXLight
// Included once by core/composition/visual_composer.c after vc_volumetric_raymarch_shared.inl.
// ============================================================================

#ifndef VC_VOLUMETRIC_ENERGY_BURST_INL
#define VC_VOLUMETRIC_ENERGY_BURST_INL

#define VC_VEB_MAX_INSTANCES 12

typedef struct {
    bool                          active;
    int                           id;
    VFX_VolumetricEnergyBurstConfig config;
    float                         timer;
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

static VC_VolumetricEnergyBurstInst    s_vebInstances[VC_VEB_MAX_INSTANCES];
static VC_VolumetricEnergyBurstShader  s_vebSh = { 0 };
static VFX_VolumetricEnergyBurstConfig s_liveVolEnergyBurstConfig;
static bool                            s_vebLiveInit = false;
static int                             s_vebNextId = 1;
static int                             s_vebActiveCount = 0;

VFX_VolumetricEnergyBurstConfig VFX_VolumetricEnergyBurst_DefaultConfig(void)
{
    return (VFX_VolumetricEnergyBurstConfig){
        .position           = { 0.0f, 1.35f, 0.0f },
        .palette            = VFX_VOL_ENERGY_PALETTE_FIRE_THUNDER,
        .scale              = 0.85f,
        .duration           = 3.15f,
        .exposure           = 0.90f,
        .smokeDensity       = 1.15f,
        .turbulence         = 1.25f,
        .refractionStrength = 1.00f,
        .maxSteps           = 40,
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
        .valPtr = (void *)&cfg->smokeDensity, .minFloat = 0.20f, .maxFloat = 2.50f, .stepFloat = 0.05f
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
        .valPtr = (void *)&cfg->maxSteps, .minInt = 20, .maxInt = 72, .stepFloat = 2.0f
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
    if (s_vebSh.tried) return;
    s_vebSh.tried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                           "core/shaders/volumetric_energy_burst.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return;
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

int VFX_ComposeVolumetricEnergyBurst(const VFX_VolumetricEnergyBurstConfig *config)
{
    VFX_VolumetricEnergyBurstConfig cfg = config ? *config : VFX_VolumetricEnergyBurst_DefaultConfig();
    cfg.scale              = Clamp(cfg.scale, 0.20f, 4.0f);
    cfg.duration           = Clamp(cfg.duration, 0.35f, 12.0f);
    cfg.exposure           = Clamp(cfg.exposure, 0.20f, 2.50f);
    cfg.smokeDensity       = Clamp(cfg.smokeDensity, 0.10f, 3.00f);
    cfg.turbulence         = Clamp(cfg.turbulence, 0.20f, 2.50f);
    cfg.refractionStrength = Clamp(cfg.refractionStrength, 0.0f, 2.0f);
    if (cfg.maxSteps < 16) cfg.maxSteps = 40;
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
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestDepth();
    SceneTargets_RequestFullResolutionDepth();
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
}

int VC_VolumetricEnergyBurst_GetActiveCount(void)
{
    return s_vebActiveCount;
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
    if (alive > 0) {
        SceneTargets_RequestSceneSnapshot();
        SceneTargets_RequestDepth();
        SceneTargets_RequestFullResolutionDepth();
    }
}

void VC_VolumetricEnergyBurst_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_vebActiveCount <= 0) return;
    SceneTargets_RequestSceneSnapshot();
    SceneTargets_RequestDepth();
    SceneTargets_RequestFullResolutionDepth();
}

void VC_VolumetricEnergyBurst_DrawRefraction(Camera3D cam)
{
    if (s_vebActiveCount <= 0) return;
    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    VolumetricEnergyBurst_EnsureShader();
    if (s_vebSh.shader.id == 0 || noiseTex.id == 0) return;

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
    BeginShaderMode(s_vebSh.shader);

    if (s_vebSh.locNoiseTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locNoiseTex, noiseTex);
    if (s_vebSh.locSceneTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locSceneTex, (hasScene > 0.5f) ? sceneTex : noiseTex);
    if (s_vebSh.locDepthTex >= 0) SetShaderValueTexture(s_vebSh.shader, s_vebSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_vebSh.locCamPos >= 0)   SetShaderValue(s_vebSh.shader, s_vebSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamR >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamU >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_vebSh.locCamF >= 0)     SetShaderValue(s_vebSh.shader, s_vebSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasScene, sceneResX, sceneResY, hasDepth };
    if (s_vebSh.locEnvParams >= 0) SetShaderValue(s_vebSh.shader, s_vebSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    for (int i = 0; i < VC_VEB_MAX_INSTANCES; i++) {
        const VC_VolumetricEnergyBurstInst *inst = &s_vebInstances[i];
        if (!inst->active) continue;

        const VFX_VolumetricEnergyBurstConfig *cfg = &inst->config;
        float dur = fmaxf(cfg->duration, 0.35f);
        float t = Clamp(inst->timer / dur, 0.0f, 1.0f);

        // Exact Phase 2 (Bùng nổ) CPU-precomputed curves from WebGL2 reference
        float blastR         = 0.24f + 2.25f * powf(t, 0.50f);
        float shellThick     = 0.24f + 0.70f * powf(t, 0.72f);
        float invShellDenom  = 1.0f / fmaxf(0.04f, shellThick * shellThick * 0.42f);
        float burstIntensity = 1.70f * expf(-t * 3.5f) + 0.10f * (1.0f - t);
        float ringR          = 0.28f + 2.95f * powf(t, 0.54f);
        float corePower      = 1.65f * expf(-t * 3.6f) + 0.10f * (1.0f - t);
        float swirlAngle     = 0.35f + 1.25f * fmaxf(0.0f, (t - 0.32f) / 0.68f);
        float maxRadius      = fminf(4.95f, fmaxf(1.35f, blastR * 1.68f + 1.15f * cfg->turbulence));

        int steps = VR_ResolveStepCount(cfg->maxSteps);
        VR_PaletteColors pal = VR_GetPalette(cfg->palette);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float centerScale[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->scale };
        float phaseParams[4] = { t, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4] = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, cfg->refractionStrength };
        float burstParams[4] = { blastR, shellThick, invShellDenom, burstIntensity };
        float animParams[4]  = { ringR, corePower, swirlAngle, maxRadius };
        float seedParams[4]  = { seedOff.x, seedOff.y, seedOff.z, 0.0f };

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

#endif // VC_VOLUMETRIC_ENERGY_BURST_INL
