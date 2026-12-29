// ============================================================================
// vc_arcane_node.inl — Standalone Generalized 3D Raymarched Arcane Vortex Node
// ============================================================================
// Decoupled, reusable 3D point-anchored swirling plasma vortex + anamorphic
// flare + 3D orbital ember VFX (no geometric rune circles), designed to pair
// with Volumetric Qi Transfer endpoints (source A / receiver B) OR stand alone
// anywhere in the game (energy arrays, casting points, portals, palm impacts):
//   - 4 behavioral modes: EMIT, ABSORB, PORTAL, IMPACT
//   - 3 3D orientations: BILLBOARD (camera-facing), GROUND (flat XZ), AXIS (custom normal)
//   - 8 dual/elemental Wuxing palettes + endpoint tone selector (A / B / Mid) + custom RGB
//   - Full-res 3D volumetric raymarched multi-ring plasma vortex (`volumetric_arcane_node.fs`)
//   - Shared zero-heap procedural 512x256 star/glow atlas + depth-occluded overlay
//   - Live SetPosition, SetNormal, SetIntensity, TriggerPulse, Stop & Kill API
// Included once by core/composition/visual_composer.c after vc_volumetric_qi_transfer.inl.
// ============================================================================

#ifndef VC_ARCANE_NODE_INL
#define VC_ARCANE_NODE_INL

#define VC_VAN_MAX_INSTANCES 24
#define VC_VAN_STOP_FADE_SEC 0.30f

static const char *const k_vanModeNames[VFX_ARCANE_NODE_MODE_COUNT] = {
    "EMIT",
    "ABSORB",
    "PORTAL",
    "IMPACT"
};

static const char *const k_vanOrientNames[VFX_ARCANE_NODE_ORIENT_COUNT] = {
    "BILLBOARD",
    "GROUND",
    "AXIS"
};

static const char *const k_vanToneNames[3] = {
    "SOURCE (A)",
    "TARGET (B)",
    "MID TONE"
};

typedef struct {
    bool                    active;
    int                     id;
    VFX_ArcaneNodeConfig    config;
    float                   timer;
    float                   intensity;
    float                   pulseTimer;
    bool                    stopping;
    float                   stopTimer;
} VC_ArcaneNodeInst;

typedef struct {
    bool   tried;
    Shader shader;
    int    locNoiseTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locCenterRadius;
    int    locPhaseParams;
    int    locStyleParams;
    int    locModeParams;
    int    locEnvParams;
    int    locSeedParams;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
    int    locNodeR;
    int    locNodeU;
    int    locNodeN;
    int    locColPrimary;
    int    locColSecondary;
    int    locColCore;
    int    locColSmoke;
} VC_ArcaneNodeShader;

static VC_ArcaneNodeInst    s_vanInstances[VC_VAN_MAX_INSTANCES];
static VC_ArcaneNodeShader  s_vanSh = { 0 };
static VFX_ArcaneNodeConfig s_liveArcaneNodeConfig;
static bool                 s_vanLiveInit = false;
static int                  s_vanNextId = 1;
static int                  s_vanActiveCount = 0;
static bool                 s_vanPreparedThisFrame = false;

const char *VFX_ArcaneNodeMode_Name(VFX_ArcaneNodeMode mode)
{
    int idx = (int)mode;
    if (idx < 0 || idx >= VFX_ARCANE_NODE_MODE_COUNT) idx = 0;
    return k_vanModeNames[idx];
}

const char *VFX_ArcaneNodeOrientation_Name(VFX_ArcaneNodeOrientation orient)
{
    int idx = (int)orient;
    if (idx < 0 || idx >= VFX_ARCANE_NODE_ORIENT_COUNT) idx = 0;
    return k_vanOrientNames[idx];
}

typedef struct {
    Vector3 primary;
    Vector3 secondary;
    Vector3 core;
    Vector3 smoke;
    Color   lightColor;
} VAN_ResolvedColors;

static VAN_ResolvedColors VAN_ResolveColors(const VFX_ArcaneNodeConfig *cfg)
{
    if (cfg->useCustomColors) {
        return (VAN_ResolvedColors){
            .primary    = cfg->colorPrimary,
            .secondary  = cfg->colorSecondary,
            .core       = cfg->colorCore,
            .smoke      = cfg->colorSmoke,
            .lightColor = VR_ColorFromVec3(cfg->colorPrimary)
        };
    }
    int idx = (int)cfg->palette;
    if (idx < 0 || idx >= VFX_QI_TRANSFER_PALETTE_COUNT) idx = 0;
    const VQT_PaletteColors *p = &k_vqtPalettes[idx];
    Vector3 prim, sec;
    if (cfg->paletteEnd == 1) {
        prim = p->colB;
        sec  = p->colMid;
    } else if (cfg->paletteEnd == 2) {
        prim = p->colMid;
        sec  = p->colB;
    } else {
        prim = p->colA;
        sec  = p->colMid;
    }
    return (VAN_ResolvedColors){
        .primary    = prim,
        .secondary  = sec,
        .core       = p->colCore,
        .smoke      = p->colSmoke,
        .lightColor = VR_ColorFromVec3(prim)
    };
}

// Compute strictly right-handed orthonormal node plane (cross(outR, outU) == outN)
static void VAN_ComputeNodeBasis(const VFX_ArcaneNodeConfig *cfg,
                                 Vector3 camR, Vector3 camU, Vector3 camF,
                                 Vector3 *outR, Vector3 *outU, Vector3 *outN)
{
    if (cfg->orientation == VFX_ARCANE_NODE_ORIENT_GROUND) {
        // Horizontal XZ ground plane (normal +Y; cross((1,0,0), (0,0,-1)) = (0,1,0))
        *outR = (Vector3){ 1.0f, 0.0f,  0.0f };
        *outU = (Vector3){ 0.0f, 0.0f, -1.0f };
        *outN = (Vector3){ 0.0f, 1.0f,  0.0f };
        return;
    }
    if (cfg->orientation == VFX_ARCANE_NODE_ORIENT_AXIS) {
        Vector3 n = cfg->normal;
        if (Vector3LengthSqr(n) < 1e-4f) n = (Vector3){ 0.0f, 0.0f, 1.0f };
        else n = Vector3Normalize(n);
        Vector3 upHint = (fabsf(n.y) < 0.94f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 0.0f, 0.0f, 1.0f };
        Vector3 r = Vector3Normalize(Vector3CrossProduct(upHint, n));
        Vector3 u = Vector3Normalize(Vector3CrossProduct(n, r));
        *outR = r;
        *outU = u;
        *outN = n;
        return;
    }
    // BILLBOARD (default): faces camera (cross(camR, camU) == -camF)
    *outR = camR;
    *outU = camU;
    *outN = (Vector3){ -camF.x, -camF.y, -camF.z };
}

static float VAN_ComputeLifeEnv(const VC_ArcaneNodeInst *inst)
{
    const VFX_ArcaneNodeConfig *cfg = &inst->config;
    float lifeEnv;
    if (cfg->mode == VFX_ARCANE_NODE_IMPACT) {
        float dur = fmaxf(cfg->duration, 0.25f);
        float u = Clamp(inst->timer / dur, 0.0f, 1.0f);
        lifeEnv = VR_Smoothstep(0.0f, 0.06f, u) * (1.0f - VR_Smoothstep(0.32f, 1.0f, u));
    } else if (cfg->looping) {
        lifeEnv = VR_Smoothstep(0.0f, 0.14f, inst->timer);
    } else {
        float dur = fmaxf(cfg->duration, 0.30f);
        float u = Clamp(inst->timer / dur, 0.0f, 1.0f);
        lifeEnv = VR_Smoothstep(0.0f, 0.07f, u) * (1.0f - VR_Smoothstep(0.84f, 1.0f, u));
    }
    if (inst->stopping) {
        float sf = 1.0f - Clamp(inst->stopTimer / VC_VAN_STOP_FADE_SEC, 0.0f, 1.0f);
        lifeEnv *= sf * sf;
    }
    return lifeEnv;
}

static float VAN_ComputePulseFlash(const VC_ArcaneNodeInst *inst)
{
    float flash = 0.0f;
    if (inst->pulseTimer >= 0.0f && inst->pulseTimer < 0.65f) {
        float u = inst->pulseTimer / 0.28f;
        flash = expf(-(u * u) * 2.4f);
    }
    if (inst->config.mode == VFX_ARCANE_NODE_IMPACT) {
        float dur = fmaxf(inst->config.duration, 0.25f);
        float u = Clamp(inst->timer / dur, 0.0f, 1.0f);
        flash = fmaxf(flash, expf(-u * 4.2f) * 1.45f);
    }
    return flash;
}

VFX_ArcaneNodeConfig VFX_ArcaneNode_DefaultConfig(void)
{
    return (VFX_ArcaneNodeConfig){
        .position       = { 0.0f, 1.45f, 0.0f },
        .normal         = { 0.0f, 0.0f,  1.0f },
        .mode           = VFX_ARCANE_NODE_EMIT,
        .orientation    = VFX_ARCANE_NODE_ORIENT_BILLBOARD,
        .palette        = VFX_QI_TRANSFER_PALETTE_DEMONIC_VOID,
        .paletteEnd     = 0,
        .radius         = 1.05f,
        .duration       = 4.00f,
        .spinSpeed      = 1.00f,
        .exposure       = 1.05f,
        .smokeDensity   = 0.45f,
        .turbulence     = 1.00f,
        .flareIntensity = 1.00f,
        .moteDensity    = 1.00f,
        .maxSteps       = 24,
        .looping        = false,
        .enableLight    = true,
        .seed           = 0u,
        .useCustomColors = false,
        .colorPrimary   = { 0.56f, 0.08f, 1.00f },
        .colorSecondary = { 0.36f, 0.11f, 1.00f },
        .colorCore      = { 0.96f, 0.91f, 1.00f },
        .colorSmoke     = { 0.022f, 0.010f, 0.044f }
    };
}

VFX_ArcaneNodeConfig *VFX_ArcaneNode_GetLiveConfig(void)
{
    if (!s_vanLiveInit) {
        s_liveArcaneNodeConfig = VFX_ArcaneNode_DefaultConfig();
        s_vanLiveInit = true;
    }
    return &s_liveArcaneNodeConfig;
}

int VFX_ArcaneNode_GetParams(VFX_ArcaneNodeConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Mode", .group = "Arcane Node", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->mode,
        .minInt = 0, .maxInt = VFX_ARCANE_NODE_MODE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vanModeNames, .enumCount = VFX_ARCANE_NODE_MODE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Orientation", .group = "Arcane Node", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->orientation,
        .minInt = 0, .maxInt = VFX_ARCANE_NODE_ORIENT_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vanOrientNames, .enumCount = VFX_ARCANE_NODE_ORIENT_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Palette", .group = "Arcane Node", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->palette,
        .minInt = 0, .maxInt = VFX_QI_TRANSFER_PALETTE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vqtPaletteNames, .enumCount = VFX_QI_TRANSFER_PALETTE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Tone End", .group = "Arcane Node", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->paletteEnd,
        .minInt = 0, .maxInt = 2,
        .stepFloat = 1.0f, .enumNames = k_vanToneNames, .enumCount = 3
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->radius, .minFloat = 0.25f, .maxFloat = 4.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Duration", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->duration, .minFloat = 0.35f, .maxFloat = 10.00f, .stepFloat = 0.10f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Spin Speed", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->spinSpeed, .minFloat = 0.00f, .maxFloat = 3.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Exposure", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->exposure, .minFloat = 0.30f, .maxFloat = 1.80f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Smoke Density", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->smokeDensity, .minFloat = 0.00f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Flare Intensity", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->flareIntensity, .minFloat = 0.00f, .maxFloat = 2.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Mote Density", .group = "Arcane Node", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->moteDensity, .minFloat = 0.00f, .maxFloat = 2.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Max Steps", .group = "Arcane Node", .type = VFX_PARAM_INT,
        .valPtr = (void *)&cfg->maxSteps, .minInt = 14, .maxInt = 48, .stepFloat = 2.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Dynamic Light", .group = "Arcane Node", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->enableLight
    };
    return n;
}

static void ArcaneNode_EnsureShader(void)
{
    if (!s_vanSh.tried) {
        s_vanSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/volumetric_arcane_node.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_vanSh.shader          = sh;
            s_vanSh.locNoiseTex     = GetShaderLocation(sh, "texture0");
            s_vanSh.locSceneTex     = GetShaderLocation(sh, "u_sceneTex");
            s_vanSh.locDepthTex     = GetShaderLocation(sh, "u_depthTex");
            s_vanSh.locCenterRadius = GetShaderLocation(sh, "u_centerRadius");
            s_vanSh.locPhaseParams  = GetShaderLocation(sh, "u_phaseParams");
            s_vanSh.locStyleParams  = GetShaderLocation(sh, "u_styleParams");
            s_vanSh.locModeParams   = GetShaderLocation(sh, "u_modeParams");
            s_vanSh.locEnvParams    = GetShaderLocation(sh, "u_envParams");
            s_vanSh.locSeedParams   = GetShaderLocation(sh, "u_seedParams");
            s_vanSh.locCamPos       = GetShaderLocation(sh, "u_camPos");
            s_vanSh.locCamR         = GetShaderLocation(sh, "u_camR");
            s_vanSh.locCamU         = GetShaderLocation(sh, "u_camU");
            s_vanSh.locCamF         = GetShaderLocation(sh, "u_camF");
            s_vanSh.locNodeR        = GetShaderLocation(sh, "u_nodeR");
            s_vanSh.locNodeU        = GetShaderLocation(sh, "u_nodeU");
            s_vanSh.locNodeN        = GetShaderLocation(sh, "u_nodeN");
            s_vanSh.locColPrimary   = GetShaderLocation(sh, "u_colPrimary");
            s_vanSh.locColSecondary = GetShaderLocation(sh, "u_colSecondary");
            s_vanSh.locColCore      = GetShaderLocation(sh, "u_colCore");
            s_vanSh.locColSmoke     = GetShaderLocation(sh, "u_colSmoke");
        }
    }
    VR_EnsureOverlayShader();
}

static int VAN_ResolveStepCount(int requestedSteps)
{
    int steps = requestedSteps;
    if (steps < 14) steps = 14;
    if (steps > 48) steps = 48;
    GfxQuality tier = GfxQuality_Get();
    if (tier == GFX_LOW && steps > 16) steps = 16;
    else if (tier == GFX_MED && steps > 20) steps = 20;
    return steps;
}

int VFX_ComposeArcaneNode(const VFX_ArcaneNodeConfig *config)
{
    VFX_ArcaneNodeConfig cfg = config ? *config : VFX_ArcaneNode_DefaultConfig();
    if ((int)cfg.mode < 0 || (int)cfg.mode >= VFX_ARCANE_NODE_MODE_COUNT) cfg.mode = VFX_ARCANE_NODE_EMIT;
    if ((int)cfg.orientation < 0 || (int)cfg.orientation >= VFX_ARCANE_NODE_ORIENT_COUNT) cfg.orientation = VFX_ARCANE_NODE_ORIENT_BILLBOARD;
    if ((int)cfg.palette < 0 || (int)cfg.palette >= VFX_QI_TRANSFER_PALETTE_COUNT) cfg.palette = VFX_QI_TRANSFER_PALETTE_DEMONIC_VOID;
    if (cfg.paletteEnd < 0 || cfg.paletteEnd > 2) cfg.paletteEnd = 0;

    cfg.radius         = Clamp(cfg.radius, 0.15f, 6.0f);
    cfg.duration       = Clamp(cfg.duration, 0.25f, 30.0f);
    cfg.spinSpeed      = Clamp(cfg.spinSpeed, 0.0f, 4.0f);
    cfg.exposure       = Clamp(cfg.exposure, 0.20f, 2.50f);
    cfg.smokeDensity   = Clamp(cfg.smokeDensity, 0.0f, 3.00f);
    cfg.turbulence     = Clamp(cfg.turbulence, 0.20f, 2.50f);
    cfg.flareIntensity = Clamp(cfg.flareIntensity, 0.0f, 2.50f);
    cfg.moteDensity    = Clamp(cfg.moteDensity, 0.0f, 2.00f);
    if (cfg.maxSteps < 14) cfg.maxSteps = 24;
    if (cfg.maxSteps > 48) cfg.maxSteps = 48;

    int slot = -1;
    float oldestTimer = -1.0f;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (!s_vanInstances[i].active) {
            slot = i;
            break;
        }
        if (s_vanInstances[i].timer > oldestTimer) {
            oldestTimer = s_vanInstances[i].timer;
            slot = i;
        }
    }
    if (slot < 0) slot = 0;

    VC_ArcaneNodeInst *inst = &s_vanInstances[slot];
    inst->active     = true;
    inst->id         = s_vanNextId++;
    if (s_vanNextId <= 0) s_vanNextId = 1;
    inst->config     = cfg;
    inst->timer      = 0.0f;
    inst->intensity  = 1.0f;
    inst->pulseTimer = -1.0f;
    inst->stopping   = false;
    inst->stopTimer  = 0.0f;

    int alive = 0;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active) alive++;
    }
    s_vanActiveCount = alive;
    SceneTargets_RequestDepth();
    return inst->id;
}

int VFX_ComposeArcaneNodeSimple(Vector3 position, VC_MaterialId mat,
                                VFX_ArcaneNodeMode mode, float radius, float duration)
{
    VFX_ArcaneNodeConfig cfg = VFX_ArcaneNode_DefaultConfig();
    cfg.position = position;
    cfg.palette  = VFX_VolumetricQiTransferPalette_FromMaterial(mat);
    cfg.mode     = mode;
    if (radius > 0.10f) cfg.radius = radius;
    if (duration <= 0.0f && mode != VFX_ARCANE_NODE_IMPACT) {
        cfg.looping = true;
    } else {
        cfg.duration = (duration > 0.10f) ? duration : ((mode == VFX_ARCANE_NODE_IMPACT) ? 0.85f : 3.5f);
        cfg.looping  = false;
    }
    return VFX_ComposeArcaneNode(&cfg);
}

bool VFX_ArcaneNode_SetPosition(int handle, Vector3 position)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) {
            s_vanInstances[i].config.position = position;
            return true;
        }
    }
    return false;
}

bool VFX_ArcaneNode_SetNormal(int handle, Vector3 normal)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) {
            s_vanInstances[i].config.normal = normal;
            return true;
        }
    }
    return false;
}

bool VFX_ArcaneNode_SetIntensity(int handle, float intensity01)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) {
            s_vanInstances[i].intensity = Clamp(intensity01, 0.0f, 3.0f);
            return true;
        }
    }
    return false;
}

void VFX_ArcaneNode_TriggerPulse(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) {
            s_vanInstances[i].pulseTimer = 0.0f;
            return;
        }
    }
}

void VFX_ArcaneNode_Stop(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) {
            s_vanInstances[i].stopping = true;
            return;
        }
    }
}

bool VFX_ArcaneNode_IsActive(int handle)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) return true;
    }
    return false;
}

void VFX_KillArcaneNode(int handle)
{
    if (handle <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        if (s_vanInstances[i].active && s_vanInstances[i].id == handle) {
            s_vanInstances[i].active = false;
        }
        if (s_vanInstances[i].active) alive++;
    }
    s_vanActiveCount = alive;
}

void VFX_ArcaneNode_KillAll(void)
{
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        s_vanInstances[i].active = false;
    }
    s_vanActiveCount = 0;
    s_vanPreparedThisFrame = false;
}

int VC_ArcaneNode_GetActiveCount(void)
{
    return s_vanActiveCount;
}

void VC_ArcaneNode_Unload(void)
{
    s_vanPreparedThisFrame = false;
}

void VC_ArcaneNode_Update(float dt)
{
    if (s_vanActiveCount <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        VC_ArcaneNodeInst *inst = &s_vanInstances[i];
        if (!inst->active) continue;

        inst->timer += dt;
        if (inst->pulseTimer >= 0.0f) {
            inst->pulseTimer += dt;
            if (inst->pulseTimer >= 0.65f) inst->pulseTimer = -1.0f;
        }
        if (inst->stopping) {
            inst->stopTimer += dt;
            if (inst->stopTimer >= VC_VAN_STOP_FADE_SEC) {
                inst->active = false;
                continue;
            }
        } else if (!inst->config.looping || inst->config.mode == VFX_ARCANE_NODE_IMPACT) {
            float dur = fmaxf(inst->config.duration, 0.25f);
            if (inst->timer >= dur) {
                inst->active = false;
                continue;
            }
        }

        if (inst->config.enableLight && inst->intensity > 0.05f) {
            float lifeEnv = VAN_ComputeLifeEnv(inst);
            float flash   = VAN_ComputePulseFlash(inst);
            float gain    = lifeEnv * inst->intensity;
            if (gain > 0.08f) {
                VAN_ResolvedColors col = VAN_ResolveColors(&inst->config);
                float lightRad = fmaxf(1.8f, inst->config.radius * 2.8f) * (0.85f + 0.35f * flash);
                VFXLight_Spawn(inst->config.position, col.lightColor, lightRad, 0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
            }
        }
        alive++;
    }
    s_vanActiveCount = alive;
    if (alive > 0) {
        SceneTargets_RequestDepth();
    }
}

void VC_ArcaneNode_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_vanActiveCount <= 0) return;
    SceneTargets_RequestDepth();
}

void VC_ArcaneNode_Prepare(Camera3D cam)
{
    (void)cam;
    s_vanPreparedThisFrame = (s_vanActiveCount > 0);
}

bool VC_ArcaneNode_HasPrepared(void)
{
    return s_vanPreparedThisFrame;
}

static void VAN_DrawNodeOverlay(const VC_ArcaneNodeInst *inst,
                                const VAN_ResolvedColors *col,
                                Vector3 nodeR, Vector3 nodeU, Vector3 nodeN,
                                Vector3 camR, Vector3 camU)
{
    const VFX_ArcaneNodeConfig *cfg = &inst->config;
    const float pi = 3.1415926535f;
    const float twoPi = 6.283185307f;

    float lifeEnv = VAN_ComputeLifeEnv(inst);
    float lifeGain = lifeEnv * inst->intensity;
    if (lifeGain <= 0.01f) return;

    float t = inst->timer * cfg->spinSpeed;
    float flash = VAN_ComputePulseFlash(inst);
    float zSign = (cfg->mode == VFX_ARCANE_NODE_ABSORB) ? 1.0f : -1.0f;
    float shine = (0.94f + 0.08f * sinf(4.0f * t) + 0.30f * flash) * lifeGain;

    float impactExpand = 1.0f;
    if (cfg->mode == VFX_ARCANE_NODE_IMPACT) {
        float u = Clamp(inst->timer / fmaxf(cfg->duration, 0.25f), 0.0f, 1.0f);
        impactExpand = 0.55f + 0.72f * powf(u, 0.42f);
    }
    float rBase = cfg->radius * impactExpand * (0.94f + 0.025f * sinf(t * 2.4f) + 0.10f * flash);
    Vector3 cPos = cfg->position;
    Vector3 sigCol  = VR_Vec3Lerp(col->primary, col->core, 0.48f);
    Vector3 fireCol = VR_Vec3Lerp(col->primary, col->core, 0.56f);

    // 1) Soft enveloping node aura (in node plane)
    VR_EmitQuadInPlane(cPos, nodeR, nodeU, rBase * 1.42f, rBase * 1.38f, 0.0f, 1, col->primary, 0.32f * shine);

    // 2) Crisp Anamorphic Cross-Flare + Pinpoint White Star Core + Pulse Starburst
    if (cfg->flareIntensity > 0.02f) {
        float fl = cfg->flareIntensity * shine;
        VR_EmitQuadInPlane(cPos, camR, camU, rBase * 1.95f, rBase * 0.036f, 0.0f, 1, fireCol, Clamp(0.78f * fl, 0.0f, 1.0f));
        VR_EmitQuadInPlane(cPos, camR, camU, rBase * 0.92f, rBase * 0.015f, 0.0f, 1, col->core, Clamp(0.90f * fl, 0.0f, 1.0f));
        VR_EmitQuadInPlane(cPos, camR, camU, rBase * 0.040f, rBase * 0.72f, 0.0f, 1, fireCol, Clamp(0.58f * fl, 0.0f, 1.0f));
        VR_EmitQuadInPlane(cPos, camR, camU, rBase * 0.42f, rBase * 0.42f,  0.0f, 1, fireCol, Clamp(0.52f * fl, 0.0f, 1.0f));
        VR_EmitQuadInPlane(cPos, camR, camU, rBase * 0.25f, rBase * 0.25f,  0.0f, 0, col->core, Clamp(0.96f * fl, 0.0f, 1.0f));

        if (flash > 0.02f) {
            float fSz = rBase * (0.78f + 0.48f * flash);
            VR_EmitQuadInPlane(cPos, camR, camU, fSz, fSz, t * 0.15f * zSign, 0, fireCol, Clamp(0.94f * flash * cfg->flareIntensity * lifeGain, 0.0f, 1.0f));
        }
    }

    // 3) Swirling 3D Orbital Embers (radiating out for EMIT/IMPACT, spiraling in for ABSORB, orbiting for PORTAL)
    if (cfg->moteDensity > 0.02f) {
        GfxQuality tier = GfxQuality_Get();
        int baseOrb = (tier == GFX_LOW) ? 28 : ((tier == GFX_MED) ? 48 : 72);
        int orbCount = (int)floorf((float)baseOrb * cfg->moteDensity + 0.5f);
        if (orbCount > 120) orbCount = 120;

        for (int j = 0; j < orbCount; j++) {
            int idx = ((j + (int)(cfg->seed & 63u) * 7) % VR_SPECK_COUNT) * 6;
            float q   = s_vrSpecks[idx + 0];
            float v   = s_vrSpecks[idx + 1];
            float b   = s_vrSpecks[idx + 2];
            float spd = s_vrSpecks[idx + 3];
            float brt = s_vrSpecks[idx + 4];
            float szr = s_vrSpecks[idx + 5];

            float f = fmodf(q + t * (0.15f + spd * 0.30f), 1.0f);
            float phase = (cfg->mode == VFX_ARCANE_NODE_ABSORB) ? (1.0f - f)
                        : ((cfg->mode == VFX_ARCANE_NODE_PORTAL) ? (0.45f + 0.45f * sinf(f * twoPi)) : f);
            float rad = rBase * (0.18f + phase * (0.62f + v * v * v * 0.90f));
            float a = twoPi * b + zSign * (phase * 1.90f + 0.65f * sinf(t * 1.05f + v * 9.0f) + t * 0.32f);
            float zOff = (v - 0.5f) * rBase * 0.34f;
            Vector3 mp = {
                cPos.x + (nodeR.x * cosf(a) + nodeU.x * sinf(a)) * rad + nodeN.x * zOff,
                cPos.y + (nodeR.y * cosf(a) + nodeU.y * sinf(a)) * rad + nodeN.y * zOff,
                cPos.z + (nodeR.z * cosf(a) + nodeU.z * sinf(a)) * rad + nodeN.z * zOff
            };
            float sz = rBase * (0.024f + szr * szr * szr * 0.062f);
            float alpha = (0.34f + 0.72f * brt) * sinf(pi * Clamp(phase, 0.0f, 1.0f)) * shine;
            if ((j % 12) == 0) {
                VR_EmitQuadInPlane(mp, camR, camU, sz * 2.8f, sz * 2.8f, a, 0, sigCol, alpha);
            } else {
                VR_EmitQuadInPlane(mp, camR, camU, sz * (1.35f + v * v * 1.60f), sz * 0.62f, a + zSign * 0.82f, 1, fireCol, alpha);
            }
        }
    }
}

void VC_ArcaneNode_DrawRefraction(Camera3D cam)
{
    s_vanPreparedThisFrame = false;
    if (s_vanActiveCount <= 0) return;

    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    Texture2D spriteAtlas = VR_EnsureStarGlowAtlas();
    VR_EnsureSpecks();
    ArcaneNode_EnsureShader();
    if (s_vanSh.shader.id == 0 || noiseTex.id == 0) return;

    int   order[VC_VAN_MAX_INSTANCES];
    float distSq[VC_VAN_MAX_INSTANCES];
    int   visCount = 0;
    for (int i = 0; i < VC_VAN_MAX_INSTANCES; i++) {
        const VC_ArcaneNodeInst *inst = &s_vanInstances[i];
        if (!inst->active || inst->intensity <= 0.005f) continue;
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

    Vector3 camR, camU, camF;
    VR_ComputeCameraBasis(cam, &camR, &camU, &camF);

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    if (sceneTex.id == 0) sceneTex = SceneTargets_GetPostBackgroundLuma();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasScene = (sceneTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;

    float sceneResX = (float)SceneTargets_GetWidth();
    float sceneResY = (float)SceneTargets_GetHeight();
    if (sceneResX < 1.0f) sceneResX = (float)GetScreenWidth();
    if (sceneResY < 1.0f) sceneResY = (float)GetScreenHeight();
    float frameIdx = (float)(s_vrFrameCounter++ & 0x3FFFu);
    float envParams[4] = { hasScene, sceneResX, sceneResY, hasDepth };

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;

    // Pass 1: Full-resolution 3D volumetric raymarched swirling plasma vortex
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    rlDisableDepthMask();
    BeginShaderMode(s_vanSh.shader);

    if (s_vanSh.locNoiseTex >= 0) SetShaderValueTexture(s_vanSh.shader, s_vanSh.locNoiseTex, noiseTex);
    if (s_vanSh.locSceneTex >= 0) SetShaderValueTexture(s_vanSh.shader, s_vanSh.locSceneTex, (hasScene > 0.5f) ? sceneTex : noiseTex);
    if (s_vanSh.locDepthTex >= 0) SetShaderValueTexture(s_vanSh.shader, s_vanSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_vanSh.locCamPos >= 0)   SetShaderValue(s_vanSh.shader, s_vanSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_vanSh.locCamR >= 0)     SetShaderValue(s_vanSh.shader, s_vanSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_vanSh.locCamU >= 0)     SetShaderValue(s_vanSh.shader, s_vanSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_vanSh.locCamF >= 0)     SetShaderValue(s_vanSh.shader, s_vanSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);
    if (s_vanSh.locEnvParams >= 0) SetShaderValue(s_vanSh.shader, s_vanSh.locEnvParams, envParams,  SHADER_UNIFORM_VEC4);

    for (int k = 0; k < visCount; k++) {
        const VC_ArcaneNodeInst *inst = &s_vanInstances[order[k]];
        const VFX_ArcaneNodeConfig *cfg = &inst->config;
        float lifeEnv = VAN_ComputeLifeEnv(inst);
        if (lifeEnv <= 0.002f) continue;

        Vector3 nodeR, nodeU, nodeN;
        VAN_ComputeNodeBasis(cfg, camR, camU, camF, &nodeR, &nodeU, &nodeN);

        VAN_ResolvedColors col = VAN_ResolveColors(cfg);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);
        int steps = VAN_ResolveStepCount(cfg->maxSteps);
        float spinSign = (cfg->mode == VFX_ARCANE_NODE_ABSORB) ? 1.0f : -1.0f;
        float flash = VAN_ComputePulseFlash(inst);
        float ringExpand = 1.0f;
        if (cfg->mode == VFX_ARCANE_NODE_IMPACT) {
            float u = Clamp(inst->timer / fmaxf(cfg->duration, 0.25f), 0.0f, 1.0f);
            ringExpand = 0.50f + 0.65f * powf(u, 0.45f);
        }
        float discThin = (cfg->orientation == VFX_ARCANE_NODE_ORIENT_BILLBOARD) ? 9.5f : 18.0f;

        float centerRadius[4] = { cfg->position.x, cfg->position.y, cfg->position.z, cfg->radius };
        float phaseParams[4]  = { inst->timer * cfg->spinSpeed, frameIdx, (float)steps, spinSign };
        float styleParams[4]  = { cfg->exposure, cfg->smokeDensity, cfg->turbulence, flash };
        float modeParams[4]   = { (float)cfg->mode, lifeEnv * inst->intensity, discThin, ringExpand };
        float seedParams[4]   = { seedOff.x, seedOff.y, seedOff.z, 0.0f };

        if (s_vanSh.locCenterRadius >= 0) SetShaderValue(s_vanSh.shader, s_vanSh.locCenterRadius, centerRadius,    SHADER_UNIFORM_VEC4);
        if (s_vanSh.locPhaseParams >= 0)  SetShaderValue(s_vanSh.shader, s_vanSh.locPhaseParams,  phaseParams,     SHADER_UNIFORM_VEC4);
        if (s_vanSh.locStyleParams >= 0)  SetShaderValue(s_vanSh.shader, s_vanSh.locStyleParams,  styleParams,     SHADER_UNIFORM_VEC4);
        if (s_vanSh.locModeParams >= 0)   SetShaderValue(s_vanSh.shader, s_vanSh.locModeParams,   modeParams,      SHADER_UNIFORM_VEC4);
        if (s_vanSh.locSeedParams >= 0)   SetShaderValue(s_vanSh.shader, s_vanSh.locSeedParams,   seedParams,      SHADER_UNIFORM_VEC4);
        if (s_vanSh.locNodeR >= 0)        SetShaderValue(s_vanSh.shader, s_vanSh.locNodeR,        &nodeR,          SHADER_UNIFORM_VEC3);
        if (s_vanSh.locNodeU >= 0)        SetShaderValue(s_vanSh.shader, s_vanSh.locNodeU,        &nodeU,          SHADER_UNIFORM_VEC3);
        if (s_vanSh.locNodeN >= 0)        SetShaderValue(s_vanSh.shader, s_vanSh.locNodeN,        &nodeN,          SHADER_UNIFORM_VEC3);
        if (s_vanSh.locColPrimary >= 0)   SetShaderValue(s_vanSh.shader, s_vanSh.locColPrimary,   &col.primary,    SHADER_UNIFORM_VEC3);
        if (s_vanSh.locColSecondary >= 0) SetShaderValue(s_vanSh.shader, s_vanSh.locColSecondary, &col.secondary,  SHADER_UNIFORM_VEC3);
        if (s_vanSh.locColCore >= 0)      SetShaderValue(s_vanSh.shader, s_vanSh.locColCore,      &col.core,       SHADER_UNIFORM_VEC3);
        if (s_vanSh.locColSmoke >= 0)     SetShaderValue(s_vanSh.shader, s_vanSh.locColSmoke,     &col.smoke,      SHADER_UNIFORM_VEC3);

        rlSetTexture(noiseTex.id);
        VR_EmitBoundingCube(cfg->position, cfg->radius * 1.06f);
        rlDrawRenderBatchActive();
    }

    rlSetTexture(0);
    EndShaderMode();

    // Pass 2: Batched crisp Anamorphic Flares & 3D Orbital Embers
    if (s_vrOverlaySh.shader.id != 0 && spriteAtlas.id != 0) {
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDisableDepthTest();
        rlDisableDepthMask();
        BeginShaderMode(s_vrOverlaySh.shader);

        if (s_vrOverlaySh.locAtlasTex >= 0) SetShaderValueTexture(s_vrOverlaySh.shader, s_vrOverlaySh.locAtlasTex, spriteAtlas);
        if (s_vrOverlaySh.locSceneTex >= 0) SetShaderValueTexture(s_vrOverlaySh.shader, s_vrOverlaySh.locSceneTex, (hasScene > 0.5f) ? sceneTex : spriteAtlas);
        if (s_vrOverlaySh.locDepthTex >= 0) SetShaderValueTexture(s_vrOverlaySh.shader, s_vrOverlaySh.locDepthTex, (hasDepth > 0.5f) ? depthTex : spriteAtlas);
        if (s_vrOverlaySh.locEnvParams >= 0) SetShaderValue(s_vrOverlaySh.shader, s_vrOverlaySh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

        for (int k = 0; k < visCount; k++) {
            const VC_ArcaneNodeInst *inst = &s_vanInstances[order[k]];
            const VFX_ArcaneNodeConfig *cfg = &inst->config;
            if (VAN_ComputeLifeEnv(inst) <= 0.002f) continue;

            Vector3 nodeR, nodeU, nodeN;
            VAN_ComputeNodeBasis(cfg, camR, camU, camF, &nodeR, &nodeU, &nodeN);
            VAN_ResolvedColors col = VAN_ResolveColors(cfg);

            float overlayParams[4] = { cfg->exposure, 1.85f, 1.0f, 0.0f };
            if (s_vrOverlaySh.locOverlayParams >= 0) SetShaderValue(s_vrOverlaySh.shader, s_vrOverlaySh.locOverlayParams, overlayParams, SHADER_UNIFORM_VEC4);
            if (s_vrOverlaySh.locColSmoke >= 0)      SetShaderValue(s_vrOverlaySh.shader, s_vrOverlaySh.locColSmoke,      &col.smoke,    SHADER_UNIFORM_VEC3);

            rlSetTexture(spriteAtlas.id);
            rlBegin(RL_QUADS);
            VAN_DrawNodeOverlay(inst, &col, nodeR, nodeU, nodeN, camR, camU);
            rlEnd();
            rlDrawRenderBatchActive();
        }

        rlSetTexture(0);
        EndShaderMode();
    }

    rlSetCullFace(RL_CULL_FACE_BACK);
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

#endif // VC_ARCANE_NODE_INL
