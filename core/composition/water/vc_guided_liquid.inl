// vc_guided_liquid.inl — Generalized Analytic Guided Liquid System
// Included once by core/composition/water/water.inl
//
// Design principles:
//   1. Single-source O(N) analytic evaluation (Halton(2,3,5) seeds + AnalyticFlow)
//      with zero per-frame allocations and zero CPU PBD grid overhead.
//   2. Backend parity: SSF, Metaball 3D, Hybrid, and Sculpted Mesh (LiquidMesh +
//      LiquidDroplets) share the exact same spine/timing/preset model.
//   3. Auto-sizing: unset particleCount / dropletRadius derive cohesive defaults
//      from emissionRadius so adjacent droplets overlap and fuse cleanly.
//   4. Unified shadows: real directional shadow-map spheres in
//      VC_GuidedLiquid_DrawShadowPass() and smart ground shadows in Draw3D
//      when shadow mapping is disabled.

#define GUIDED_LIQUID_MAX_INSTANCES     16
#define GUIDED_LIQUID_MAX_SAMPLES       2800
#define GUIDED_LIQUID_MAX_SPLASH        400
#define GUIDED_LIQUID_TOTAL_CAP         (GUIDED_LIQUID_MAX_SAMPLES + GUIDED_LIQUID_MAX_SPLASH)
#define GUIDED_LIQUID_MAX_IMPACT_SHEETS 4

typedef struct {
    bool active;
    int handle;
    VFX_GuidedLiquidConfig cfg;
    float age;
    float travelTime;
    float impactTime;
    float totalDuration;
    bool impactTriggered;
    float lastRippleAge;
    float shedAccum;
    LiquidDesc material;
    LiquidMeshSheetDesc impactSheets[GUIDED_LIQUID_MAX_IMPACT_SHEETS];
    int impactSheetCount;
} GuidedLiquidInstance;

static GuidedLiquidInstance s_glInstances[GUIDED_LIQUID_MAX_INSTANCES];
static int s_glNextHandle = 1;
static VFX_GuidedLiquidConfig s_glLiveConfig;
static bool s_glLiveInit = false;
static VFX_GuidedLiquidPreset s_glLastLivePreset = VFX_LIQUID_PRESET_WATER_ORB;
static AnalyticFlowSample s_glEvalBuf[GUIDED_LIQUID_TOTAL_CAP];

// ── Enum Name Tables ──────────────────────────────────────────────────────────

static const char *const s_glPresetNames[VFX_LIQUID_PRESET_COUNT] = {
    "Custom",
    "Water Orb",
    "Torrent Jet",
    "Vortex Dragon",
    "Sky Deluge",
    "Spring Geyser",
    "Whip Lash",
    "Lotus Burst"
};

static const char *const s_glSpawnNames[VFX_LIQUID_SPAWN_COUNT] = {
    "Burst Ejection",
    "Stream Jet",
    "Surround Ring",
    "Orbital Converge",
    "Ground Gush",
    "Cone Spray"
};

static const char *const s_glShapeNames[VFX_LIQUID_SHAPE_COUNT] = {
    "Volume Sphere",
    "Toroidal Ring",
    "Cylinder Column",
    "Double Helix",
    "Planar Disc"
};

static const char *const s_glTrajNames[VFX_LIQUID_TRAJ_COUNT] = {
    "Parabolic Arc",
    "Guided Homing",
    "Spiral Corkscrew",
    "High Catapult",
    "Jet Stream",
    "Serpentine Wave"
};

static const char *const s_glImpactNames[VFX_LIQUID_IMPACT_COUNT] = {
    "Splash Crown",
    "Expanding Puddle",
    "Vortex Maelstrom",
    "Explosive Burst",
    "Deluge Cascade",
    "Piercing Drill"
};

static const char *const s_glBackendNames[VFX_LIQUID_BACKEND_COUNT] = {
    "Metaball 3D",
    "Screen Space Fluid",
    "Hybrid",
    "Sculpted Mesh"
};

static const char *const s_glProfileNames[5] = {
    "Water",
    "Poison",
    "Mud",
    "Lava",
    "Liquid Metal"
};

const char *VFX_GuidedLiquidPreset_Name(VFX_GuidedLiquidPreset preset)
{
    if ((int)preset < 0 || preset >= VFX_LIQUID_PRESET_COUNT) return "Unknown";
    return s_glPresetNames[preset];
}

const char *VFX_LiquidSpawnMode_Name(VFX_LiquidSpawnMode mode)
{
    if ((int)mode < 0 || mode >= VFX_LIQUID_SPAWN_COUNT) return "Unknown";
    return s_glSpawnNames[mode];
}

const char *VFX_LiquidEmissionShape_Name(VFX_LiquidEmissionShape shape)
{
    if ((int)shape < 0 || shape >= VFX_LIQUID_SHAPE_COUNT) return "Unknown";
    return s_glShapeNames[shape];
}

const char *VFX_LiquidTrajectory_Name(VFX_LiquidTrajectoryMode traj)
{
    if ((int)traj < 0 || traj >= VFX_LIQUID_TRAJ_COUNT) return "Unknown";
    return s_glTrajNames[traj];
}

const char *VFX_LiquidImpact_Name(VFX_LiquidImpactMode impact)
{
    if ((int)impact < 0 || impact >= VFX_LIQUID_IMPACT_COUNT) return "Unknown";
    return s_glImpactNames[impact];
}

const char *VFX_LiquidBackend_Name(VFX_LiquidRenderBackend backend)
{
    if ((int)backend < 0 || backend >= VFX_LIQUID_BACKEND_COUNT) return "Unknown";
    return s_glBackendNames[backend];
}

// ── Helpers ───────────────────────────────────────────────────────────────────

static float GL_SmoothStep(float e0, float e1, float x)
{
    float t = Clamp((x - e0) / fmaxf(e1 - e0, 1e-5f), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float GL_GroundY(float x, float z, float fallbackY)
{
    float gy = MapManager_GetGroundHeightAt(x, z);
    float baseY = isfinite(gy) ? gy : fallbackY;
    float waterY = 0.0f, waterDepth = 0.0f;
    if (MapManager_GetWaterInfoAt(x, z, &waterY, &waterDepth) && waterDepth > 0.01f) {
        return fmaxf(baseY, waterY);
    }
    return baseY;
}

static void GL_ComputeBasis(Vector3 dir, Vector3 *outFwd, Vector3 *outRight, Vector3 *outUp)
{
    float len = Vector3Length(dir);
    Vector3 fwd = (len > 1e-4f) ? Vector3Scale(dir, 1.0f / len) : (Vector3){0.0f, 0.0f, 1.0f};
    Vector3 refUp = (fabsf(fwd.y) > 0.92f) ? (Vector3){0.0f, 0.0f, 1.0f} : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 right = Vector3Normalize(Vector3CrossProduct(refUp, fwd));
    Vector3 up = Vector3Normalize(Vector3CrossProduct(fwd, right));
    *outFwd = fwd;
    *outRight = right;
    *outUp = up;
}

static void GL_ResolveCountsAndRadii(const VFX_GuidedLiquidConfig *cfg,
                                      int *outCount,
                                      float *outEmitR,
                                      float *outDropR,
                                      int *outSplashCount)
{
    float emitR = (cfg->emissionRadius > 0.02f) ? Clamp(cfg->emissionRadius, 0.05f, 5.0f) : 0.42f;
    float dropR = (cfg->dropletRadius > 0.005f)
                      ? Clamp(cfg->dropletRadius, 0.025f, 0.35f)
                      : Clamp(emitR * 0.22f, 0.065f, 0.14f);
    int count = (cfg->particleCount > 0)
                    ? (int)Clamp((float)cfg->particleCount, 16.0f, (float)GUIDED_LIQUID_MAX_SAMPLES)
                    : (int)Clamp(roundf(420.0f + emitR * 220.0f), 420.0f, 640.0f);
    int splash = (cfg->splashDropletCount > 0)
                     ? (int)Clamp((float)cfg->splashDropletCount, 0.0f, (float)GUIDED_LIQUID_MAX_SPLASH)
                     : 64;
    *outCount = count;
    *outEmitR = emitR;
    *outDropR = dropR;
    *outSplashCount = splash;
}

static LiquidDesc GL_BuildMaterial(const VFX_GuidedLiquidConfig *cfg)
{
    LiquidDesc mat = LiquidSurface_DielectricDesc(cfg->liquidBodyColor, cfg->liquidGlowColor,
                                                  cfg->liquidFoamColor);
    LiquidDesc profile = LiquidSurface_ProfileDesc((LiquidMotionProfile)cfg->liquidProfile);
    bool defaults = ColorIsEqual(mat.body, (Color)LIQUID_WATER_BODY) &&
                    ColorIsEqual(mat.glow, (Color)LIQUID_WATER_CREST) &&
                    ColorIsEqual(mat.soft, (Color)LIQUID_WATER_FOAM);
    if (defaults || !mat.body.a) mat.body = profile.body;
    if (defaults || !mat.glow.a) mat.glow = profile.glow;
    if (defaults || !mat.soft.a) mat.soft = profile.soft;
    mat.waterOptics = cfg->liquidProfile == LIQUID_MOTION_WATER;
    mat.ior = (cfg->ior > 1.0f) ? cfg->ior : 1.333f;
    mat.foam = Clamp(cfg->foamAmount, 0.0f, 1.0f);

    if (cfg->liquidProfile == 3) { // Lava
        mat.liquidClass = LIQUID_CLASS_EMISSIVE;
        mat.emission = 2.2f;
        mat.roughnessScale = 1.4f;
        mat.opacityPerMetre = 6.0f;
    } else if (cfg->liquidProfile == 4) { // Liquid Metal
        mat.liquidClass = LIQUID_CLASS_CONDUCTOR;
        mat.ior = 2.5f;
        mat.roughnessScale = 0.28f;
        mat.opacityPerMetre = 8.0f;
    } else if (cfg->liquidProfile == 2) { // Mud
        mat.liquidClass = LIQUID_CLASS_DIELECTRIC;
        mat.roughnessScale = 1.6f;
        mat.opacityPerMetre = 7.5f;
    } else if (cfg->liquidProfile == 1) { // Poison
        mat.liquidClass = LIQUID_CLASS_DIELECTRIC;
        mat.emission = 0.35f;
        mat.opacityPerMetre = 2.4f;
    }
    return mat;
}

static void GL_SetWaterColors(VFX_GuidedLiquidConfig *cfg)
{
    LiquidDesc water = LiquidSurface_ProfileDesc(LIQUID_MOTION_WATER);
    cfg->liquidBodyColor = water.body;
    cfg->liquidGlowColor = water.glow;
    cfg->liquidFoamColor = water.soft;
}

// ── Default & Preset Configurations ──────────────────────────────────────────

VFX_GuidedLiquidConfig VFX_GuidedLiquid_DefaultConfig(void)
{
    VFX_GuidedLiquidConfig cfg = {0};
    cfg.preset = VFX_LIQUID_PRESET_WATER_ORB;
    cfg.spawnMode = VFX_LIQUID_SPAWN_BURST;
    cfg.emissionShape = VFX_LIQUID_SHAPE_SPHERE;
    cfg.trajectoryMode = VFX_LIQUID_TRAJ_PARABOLIC_ARC;
    cfg.impactMode = VFX_LIQUID_IMPACT_SPLASH_CROWN;
    cfg.renderBackend = VFX_LIQUID_BACKEND_SSF;
    cfg.liquidProfile = 0;

    // 0 = auto-derived from emissionRadius in GL_ResolveCountsAndRadii,
    // or explicitly populated by ApplyPreset so the inspector shows clear values.
    cfg.particleCount = 640;
    cfg.emissionRadius = 0.36f;
    cfg.emissionInnerRadius = 0.0f;
    cfg.coneAngleDeg = 18.0f;
    cfg.dropletRadius = 0.088f;
    cfg.blobVariation = 0.24f;
    cfg.emergeDuration = 0.0f;
    cfg.hoverDuration = 0.0f;
    cfg.launchStaggerDelay = 0.0f;

    cfg.source = (Vector3){4.5f, 1.25f, 4.4f};
    cfg.target = (Vector3){10.5f, 0.25f, 4.4f};
    cfg.travelSpeed = 12.0f;
    cfg.arcHeight = 1.6f;
    cfg.arcVariation = 0.18f;
    cfg.guideRadius = 0.40f;
    cfg.pullForceN = 2.8f;
    cfg.forwardForceN = 1.2f;
    cfg.swirlSpeed = 5.5f;
    cfg.turbulenceSpeed = 0.45f;
    cfg.fluidDrag = 0.6f;
    cfg.gravityScale = 1.0f;
    cfg.emitMistTrail = false;
    cfg.emitQiRibbon = false;
    cfg.ribbonWidth = 0.18f;

    cfg.splashDropletCount = 64;
    cfg.splashVelocity = 4.2f;
    cfg.wetRadius = 1.8f;
    cfg.wetDuration = 3.0f;
    cfg.puddleRadius = 1.8f;
    cfg.puddleDuration = 3.0f;
    cfg.impactCrown = true;
    cfg.impactShockRing = false;
    cfg.impactDecal = false;
    cfg.impactMistRadius = 0.8f;
    cfg.impactShake = 0.0f;
    cfg.windBlastRadius = 1.5f;

    GL_SetWaterColors(&cfg);
    cfg.ior = 1.333f;
    cfg.specularPower = 96.0f;
    cfg.foamAmount = 0.42f;
    cfg.threshold = 1.0f;
    cfg.cohesionScale = 1.0f;
    return cfg;
}

VFX_GuidedLiquidConfig *VFX_GuidedLiquid_GetLiveConfig(void)
{
    if (!s_glLiveInit) {
        s_glLiveConfig = VFX_GuidedLiquid_DefaultConfig();
        s_glLiveInit = true;
        const char *envBackend = getenv("WUXING_GUIDED_LIQUID_BACKEND");
        if (envBackend && envBackend[0] != '\0') {
            if (strcmp(envBackend, "mesh") == 0 || strcmp(envBackend, "3") == 0) {
                s_glLiveConfig.renderBackend = VFX_LIQUID_BACKEND_MESH;
            } else if (strcmp(envBackend, "ssf") == 0 || strcmp(envBackend, "1") == 0) {
                s_glLiveConfig.renderBackend = VFX_LIQUID_BACKEND_SSF;
            } else if (strcmp(envBackend, "metaball") == 0 || strcmp(envBackend, "0") == 0) {
                s_glLiveConfig.renderBackend = VFX_LIQUID_BACKEND_METABALL3D;
            } else if (strcmp(envBackend, "hybrid") == 0 || strcmp(envBackend, "2") == 0) {
                s_glLiveConfig.renderBackend = VFX_LIQUID_BACKEND_HYBRID;
            }
        }
        const char *envPreset = getenv("WUXING_GUIDED_LIQUID_PRESET");
        if (envPreset && envPreset[0] != '\0') {
            int p = atoi(envPreset);
            if (p >= 0 && p < VFX_LIQUID_PRESET_COUNT) {
                VFX_GuidedLiquid_ApplyPreset(&s_glLiveConfig, (VFX_GuidedLiquidPreset)p);
            }
        }
    }
    return &s_glLiveConfig;
}

void VFX_GuidedLiquid_ApplyPreset(VFX_GuidedLiquidConfig *cfg, VFX_GuidedLiquidPreset preset)
{
    if (!cfg) return;
    VFX_LiquidRenderBackend keepBackend = cfg->renderBackend;
    Vector3 keepSrc = cfg->source;
    Vector3 keepDst = cfg->target;
    *cfg = VFX_GuidedLiquid_DefaultConfig();
    cfg->renderBackend = keepBackend;
    if (Vector3LengthSqr(keepSrc) > 1e-4f) cfg->source = keepSrc;
    if (Vector3LengthSqr(keepDst) > 1e-4f) cfg->target = keepDst;
    cfg->preset = preset;

    switch (preset) {
    case VFX_LIQUID_PRESET_TORRENT_JET:
        cfg->spawnMode = VFX_LIQUID_SPAWN_STREAM;
        cfg->emissionShape = VFX_LIQUID_SHAPE_CYLINDER;
        cfg->trajectoryMode = VFX_LIQUID_TRAJ_JET_STREAM;
        cfg->impactMode = VFX_LIQUID_IMPACT_PIERCING_DRILL;
        cfg->particleCount = 720;
        cfg->emissionRadius = 0.18f;
        cfg->dropletRadius = 0.072f;
        cfg->coneAngleDeg = 8.0f;
        cfg->launchStaggerDelay = 0.32f;
        cfg->travelSpeed = 18.0f;
        cfg->arcHeight = 0.20f;
        cfg->swirlSpeed = 9.0f;
        break;
    case VFX_LIQUID_PRESET_VORTEX_DRAGON:
        cfg->spawnMode = VFX_LIQUID_SPAWN_STREAM;
        cfg->emissionShape = VFX_LIQUID_SHAPE_HELIX;
        cfg->trajectoryMode = VFX_LIQUID_TRAJ_SPIRAL_CORKSCREW;
        cfg->impactMode = VFX_LIQUID_IMPACT_VORTEX_MAELSTROM;
        cfg->particleCount = 720;
        cfg->emissionRadius = 0.30f;
        cfg->dropletRadius = 0.084f;
        cfg->launchStaggerDelay = 0.40f;
        cfg->travelSpeed = 13.5f;
        cfg->arcHeight = 1.3f;
        cfg->guideRadius = 0.58f;
        cfg->swirlSpeed = 15.0f;
        break;
    case VFX_LIQUID_PRESET_ORBITAL_DELUGE:
        cfg->spawnMode = VFX_LIQUID_SPAWN_ORBITAL_CONVERGE;
        cfg->emissionShape = VFX_LIQUID_SHAPE_RING;
        cfg->trajectoryMode = VFX_LIQUID_TRAJ_HIGH_CATAPULT;
        cfg->impactMode = VFX_LIQUID_IMPACT_DELUGE_CASCADE;
        cfg->particleCount = 720;
        cfg->emissionRadius = 0.95f;
        cfg->emissionInnerRadius = 0.48f;
        cfg->dropletRadius = 0.095f;
        cfg->emergeDuration = 0.38f;
        cfg->hoverDuration = 0.22f;
        cfg->travelSpeed = 11.0f;
        cfg->arcHeight = 3.2f;
        cfg->swirlSpeed = 9.5f;
        break;
    case VFX_LIQUID_PRESET_SPRING_GUSH:
        cfg->spawnMode = VFX_LIQUID_SPAWN_GROUND_GUSH;
        cfg->emissionShape = VFX_LIQUID_SHAPE_DISC;
        cfg->trajectoryMode = VFX_LIQUID_TRAJ_HIGH_CATAPULT;
        cfg->impactMode = VFX_LIQUID_IMPACT_SPLASH_CROWN;
        cfg->particleCount = 640;
        cfg->emissionRadius = 0.48f;
        cfg->dropletRadius = 0.088f;
        cfg->emergeDuration = 0.25f;
        cfg->travelSpeed = 11.5f;
        cfg->arcHeight = 2.8f;
        break;
    case VFX_LIQUID_PRESET_WHIP_LASH:
        cfg->spawnMode = VFX_LIQUID_SPAWN_STREAM;
        cfg->emissionShape = VFX_LIQUID_SHAPE_HELIX;
        cfg->trajectoryMode = VFX_LIQUID_TRAJ_SERPENTINE_WAVE;
        cfg->impactMode = VFX_LIQUID_IMPACT_SPLASH_CROWN;
        cfg->particleCount = 680;
        cfg->emissionRadius = 0.20f;
        cfg->dropletRadius = 0.074f;
        cfg->launchStaggerDelay = 0.28f;
        cfg->travelSpeed = 16.5f;
        cfg->arcHeight = 0.75f;
        cfg->guideRadius = 0.48f;
        cfg->swirlSpeed = 12.0f;
        break;
    case VFX_LIQUID_PRESET_LOTUS_BURST:
        cfg->spawnMode = VFX_LIQUID_SPAWN_ORBITAL_CONVERGE;
        cfg->emissionShape = VFX_LIQUID_SHAPE_SPHERE;
        cfg->trajectoryMode = VFX_LIQUID_TRAJ_GUIDED_HOMING;
        cfg->impactMode = VFX_LIQUID_IMPACT_EXPLOSIVE_BURST;
        cfg->particleCount = 680;
        cfg->emissionRadius = 0.32f;
        cfg->dropletRadius = 0.086f;
        cfg->emergeDuration = 0.22f;
        cfg->travelSpeed = 14.0f;
        cfg->arcHeight = 1.15f;
        cfg->wetRadius = 2.6f;
        cfg->splashDropletCount = 96;
        cfg->impactShockRing = true;
        break;
    case VFX_LIQUID_PRESET_WATER_ORB:
    case VFX_LIQUID_PRESET_CUSTOM:
    default:
        break;
    }
    s_glLastLivePreset = cfg->preset;
}

VFX_GuidedLiquidConfig VFX_GuidedLiquid_PresetConfig(VFX_GuidedLiquidPreset preset)
{
    VFX_GuidedLiquidConfig cfg = VFX_GuidedLiquid_DefaultConfig();
    VFX_GuidedLiquid_ApplyPreset(&cfg, preset);
    return cfg;
}

// ── Inspector Parameters ──────────────────────────────────────────────────────

int VFX_GuidedLiquid_GetParams(VFX_GuidedLiquidConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    int n = 0;
    #define ADD_ENUM(lbl, grp, ptr, names, cnt) do { \
        if (n < maxParams) { \
            outParams[n++] = (VFX_ParamDef){lbl, grp, VFX_PARAM_ENUM, (void*)(ptr), 0, (cnt)-1, 0, 0, 0, (names), (cnt)}; \
        } \
    } while (0)
    #define ADD_INT(lbl, grp, ptr, mn, mx) do { \
        if (n < maxParams) { \
            outParams[n++] = (VFX_ParamDef){lbl, grp, VFX_PARAM_INT, (void*)(ptr), (mn), (mx), 0, 0, 0, NULL, 0}; \
        } \
    } while (0)
    #define ADD_FLOAT(lbl, grp, ptr, mn, mx, st) do { \
        if (n < maxParams) { \
            outParams[n++] = (VFX_ParamDef){lbl, grp, VFX_PARAM_FLOAT, (void*)(ptr), 0, 0, (mn), (mx), (st), NULL, 0}; \
        } \
    } while (0)
    #define ADD_BOOL(lbl, grp, ptr) do { \
        if (n < maxParams) { \
            outParams[n++] = (VFX_ParamDef){lbl, grp, VFX_PARAM_BOOL, (void*)(ptr), 0, 1, 0, 0, 0, NULL, 0}; \
        } \
    } while (0)

    ADD_ENUM("Preset", "Preset", &cfg->preset, s_glPresetNames, VFX_LIQUID_PRESET_COUNT);
    ADD_ENUM("Render Backend", "Preset", &cfg->renderBackend, s_glBackendNames, VFX_LIQUID_BACKEND_COUNT);
    ADD_ENUM("Liquid Profile", "Preset", &cfg->liquidProfile, s_glProfileNames, 5);

    ADD_ENUM("Spawn Mode", "Emission", &cfg->spawnMode, s_glSpawnNames, VFX_LIQUID_SPAWN_COUNT);
    ADD_ENUM("Emission Shape", "Emission", &cfg->emissionShape, s_glShapeNames, VFX_LIQUID_SHAPE_COUNT);
    ADD_INT("Droplet Count", "Emission", &cfg->particleCount, 16, GUIDED_LIQUID_MAX_SAMPLES);
    ADD_FLOAT("Emission Radius m", "Emission", &cfg->emissionRadius, 0.08f, 3.0f, 0.05f);
    ADD_FLOAT("Inner Radius m", "Emission", &cfg->emissionInnerRadius, 0.0f, 2.5f, 0.05f);
    ADD_FLOAT("Cone Angle deg", "Emission", &cfg->coneAngleDeg, 5.0f, 90.0f, 2.5f);
    ADD_FLOAT("Droplet Radius m", "Emission", &cfg->dropletRadius, 0.02f, 0.35f, 0.005f);
    ADD_FLOAT("Blob Variation", "Emission", &cfg->blobVariation, 0.0f, 0.8f, 0.05f);
    ADD_FLOAT("Emerge Duration s", "Emission", &cfg->emergeDuration, 0.0f, 2.0f, 0.05f);
    ADD_FLOAT("Hover Duration s", "Emission", &cfg->hoverDuration, 0.0f, 1.5f, 0.05f);
    ADD_FLOAT("Launch Stagger s", "Emission", &cfg->launchStaggerDelay, 0.0f, 1.0f, 0.04f);

    ADD_ENUM("Trajectory", "Flight", &cfg->trajectoryMode, s_glTrajNames, VFX_LIQUID_TRAJ_COUNT);
    ADD_FLOAT("Travel Speed m/s", "Flight", &cfg->travelSpeed, 3.0f, 35.0f, 0.5f);
    ADD_FLOAT("Arc Height m", "Flight", &cfg->arcHeight, 0.0f, 8.0f, 0.15f);
    ADD_FLOAT("Guide Radius m", "Flight", &cfg->guideRadius, 0.05f, 2.5f, 0.05f);
    ADD_FLOAT("Swirl Speed rad/s", "Flight", &cfg->swirlSpeed, 0.0f, 25.0f, 0.5f);
    ADD_FLOAT("Cohesion Scale", "Flight", &cfg->cohesionScale, 0.3f, 2.5f, 0.1f);

    ADD_ENUM("Impact Mode", "Impact", &cfg->impactMode, s_glImpactNames, VFX_LIQUID_IMPACT_COUNT);
    ADD_INT("Splash Count", "Impact", &cfg->splashDropletCount, 0, GUIDED_LIQUID_MAX_SPLASH);
    ADD_FLOAT("Splash Velocity m/s", "Impact", &cfg->splashVelocity, 1.0f, 12.0f, 0.25f);
    ADD_FLOAT("Wet Radius m", "Impact", &cfg->wetRadius, 0.2f, 5.0f, 0.2f);
    ADD_BOOL("Impact Crown", "Impact", &cfg->impactCrown);

    ADD_FLOAT("IOR", "Optics", &cfg->ior, 1.05f, 2.8f, 0.02f);
    ADD_FLOAT("Foam Amount", "Optics", &cfg->foamAmount, 0.0f, 1.0f, 0.05f);
    ADD_FLOAT("Metaball Threshold", "Optics", &cfg->threshold, 0.5f, 1.8f, 0.05f);

    #undef ADD_ENUM
    #undef ADD_INT
    #undef ADD_FLOAT
    #undef ADD_BOOL
    return n;
}

// ── Deterministic O(N) Analytic Trajectory Evaluator ──────────────────────────

static Vector3 GL_ShapeOffset(VFX_LiquidEmissionShape shape,
                              float h0, float h1, float h2,
                              float emitR, float innerR,
                              Vector3 fwd, Vector3 right, Vector3 up)
{
    float ang = h0 * 2.0f * PI;
    float rNorm = sqrtf(Clamp(h1, 0.02f, 1.0f));
    float r = Lerp(Clamp(innerR, 0.0f, emitR * 0.9f), emitR, rNorm);

    switch (shape) {
    case VFX_LIQUID_SHAPE_RING: {
        float ringR = Lerp(fmaxf(innerR, emitR * 0.55f), emitR, h1);
        float thick = (h2 - 0.5f) * emitR * 0.28f;
        return Vector3Add(Vector3Scale(right, cosf(ang) * ringR),
                          Vector3Add(Vector3Scale(up, sinf(ang) * ringR),
                                     Vector3Scale(fwd, thick)));
    }
    case VFX_LIQUID_SHAPE_CYLINDER: {
        float axial = (h2 - 0.5f) * emitR * 1.6f;
        float rad = emitR * 0.55f * sqrtf(h1);
        return Vector3Add(Vector3Scale(fwd, axial),
                          Vector3Add(Vector3Scale(right, cosf(ang) * rad),
                                     Vector3Scale(up, sinf(ang) * rad)));
    }
    case VFX_LIQUID_SHAPE_HELIX: {
        float strand = (h2 > 0.5f) ? PI : 0.0f;
        float phase = h1 * 2.0f * PI + strand;
        float axial = (h1 - 0.5f) * emitR * 1.8f;
        float rad = emitR * 0.55f;
        return Vector3Add(Vector3Scale(fwd, axial),
                          Vector3Add(Vector3Scale(right, cosf(phase) * rad),
                                     Vector3Scale(up, sinf(phase) * rad)));
    }
    case VFX_LIQUID_SHAPE_DISC: {
        return Vector3Add(Vector3Scale(right, cosf(ang) * r),
                          Vector3Scale(fwd, sinf(ang) * r * 0.7f));
    }
    case VFX_LIQUID_SHAPE_SPHERE:
    default: {
        // Pack tightly within 0.65 * emitR so droplets overlap into one cohesive orb
        float z = 2.0f * h1 - 1.0f;
        float xy = sqrtf(fmaxf(0.0f, 1.0f - z * z));
        float rad = emitR * 0.65f * powf(Clamp(h2, 0.05f, 1.0f), 0.38f);
        return Vector3Add(Vector3Scale(right, cosf(ang) * xy * rad),
                          Vector3Add(Vector3Scale(up, z * rad),
                                     Vector3Scale(fwd, sinf(ang) * xy * rad)));
    }
    }
}

static Vector3 GL_SpinePos(const VFX_GuidedLiquidConfig *cfg,
                           float u, float age,
                           Vector3 fwd, Vector3 right, Vector3 up)
{
    u = Clamp(u, 0.0f, 1.0f);
    Vector3 p = Vector3Lerp(cfg->source, cfg->target, u);
    float env = sinf(u * PI);

    switch (cfg->trajectoryMode) {
    case VFX_LIQUID_TRAJ_GUIDED_HOMING: {
        float sCurve = u * u * (3.0f - 2.0f * u);
        p = Vector3Lerp(cfg->source, cfg->target, sCurve);
        p.y += env * cfg->arcHeight;
        p = Vector3Add(p, Vector3Scale(right, sinf(u * PI * 1.5f) * cfg->guideRadius * 0.6f * env));
        break;
    }
    case VFX_LIQUID_TRAJ_SPIRAL_CORKSCREW: {
        float theta = u * 4.0f * PI + age * cfg->swirlSpeed * 0.6f;
        float r = cfg->guideRadius * env;
        p.y += env * cfg->arcHeight * 0.75f;
        p = Vector3Add(p, Vector3Add(Vector3Scale(right, cosf(theta) * r),
                                     Vector3Scale(up, sinf(theta) * r)));
        break;
    }
    case VFX_LIQUID_TRAJ_HIGH_CATAPULT: {
        float peak = fmaxf(cfg->arcHeight, 2.8f);
        p.y += 4.0f * u * (1.0f - u) * peak;
        break;
    }
    case VFX_LIQUID_TRAJ_JET_STREAM: {
        p.y += env * fminf(cfg->arcHeight, 0.35f);
        break;
    }
    case VFX_LIQUID_TRAJ_SERPENTINE_WAVE: {
        float wave = sinf(u * 3.0f * PI - age * 7.5f) * cfg->guideRadius * env;
        float lift = cosf(u * 2.0f * PI - age * 5.0f) * cfg->guideRadius * 0.35f * env;
        p.y += env * cfg->arcHeight * 0.65f;
        p = Vector3Add(p, Vector3Add(Vector3Scale(right, wave), Vector3Scale(up, lift)));
        break;
    }
    case VFX_LIQUID_TRAJ_PARABOLIC_ARC:
    default:
        p.y += env * cfg->arcHeight;
        break;
    }
    return p;
}

/* Surface tension keeps a burst centred on the guide. Both the sample
 * cloud and its mesh envelope use the same transverse and axial scales. */
static float GL_TransverseScale(const VFX_GuidedLiquidConfig *cfg, float u, float breath)
{
    float swell = u > 0.78f ? sinf(((u - 0.78f) / 0.22f) * PI) * 0.28f : 0.0f;
    float taper = cfg->trajectoryMode == VFX_LIQUID_TRAJ_JET_STREAM
                    ? Lerp(0.80f, 0.48f, u) : 1.0f - 0.16f * sinf(u * PI);
    return taper * breath + swell;
}

typedef struct {
    const VFX_GuidedLiquidConfig *cfg;
    Vector3 fwd, right, up;
    float age;
    float uTail, uHead;
    float baseRx, baseRy;
    float helixPhase;
    float helixRadius;
    float coneAng;
    float coneTilt;
    float foamBase;
    bool isJet;
    bool isBlade;
    bool isConeStrand;
} GLMeshBodyCtx;

typedef struct {
    Vector3 center;
    Vector3 right, up, fwd;
    float majorR;
    float tubeR;
    float age;
    float foam;
} GLMeshRingCtx;

static LiquidMeshTubeSample GLMesh_EvalMainBody(float u, void *userData);
static LiquidMeshTubeSample GLMesh_EvalRingTorus(float u, void *userData);

static GLMeshRingCtx GL_FlightRing(const VFX_GuidedLiquidConfig *cfg, float u, float age,
                                   Vector3 fwd, Vector3 right, Vector3 up,
                                   float shapeR, float dropR, float foam)
{
    float inner = fmaxf(cfg->emissionInnerRadius, shapeR * 0.55f);
    float scale = GL_TransverseScale(cfg, u, 1.0f);
    GLMeshRingCtx ring = {
        .center = GL_SpinePos(cfg, u, age, fwd, right, up),
        .majorR = 0.5f * (inner + shapeR) * scale,
        .tubeR = fabsf(shapeR - inner) * 0.5f * scale + dropR,
        .age = age, .foam = foam + 0.10f
    };
    Vector3 a = GL_SpinePos(cfg, fmaxf(u - 0.01f, 0.0f), age, fwd, right, up);
    Vector3 b = GL_SpinePos(cfg, fminf(u + 0.01f, 1.0f), age, fwd, right, up);
    GL_ComputeBasis(Vector3Subtract(b, a), &ring.fwd, &ring.right, &ring.up);
    return ring;
}

static GLMeshBodyCtx GL_StreamBody(const VFX_GuidedLiquidConfig *cfg, float age, float tail, float head,
                                   Vector3 fwd, Vector3 right, Vector3 up, float shapeR, int strand)
{
    bool twin = cfg->emissionShape == VFX_LIQUID_SHAPE_HELIX;
    float rx = twin ? fmaxf(shapeR * 0.54f, 0.085f) : fmaxf(shapeR * 0.72f, 0.10f);
    return (GLMeshBodyCtx){
        .cfg = cfg, .age = age, .uTail = tail, .uHead = head,
        .fwd = fwd, .right = right, .up = up,
        .baseRx = rx, .baseRy = twin ? fmaxf(shapeR * 0.48f, 0.078f) : rx * 0.92f,
        .helixPhase = strand * PI, .helixRadius = twin ? fmaxf(shapeR * 0.58f, 0.11f) : 0.0f,
        .foamBase = Clamp(cfg->foamAmount * 0.24f, 0.02f, 0.22f),
        .isJet = !twin || cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM
    };
}

/* Sample the mesh's own centreline and section radii once per station.
 * SSF splats occupy the interior, so their radii count towards the envelope. */
#define GL_STREAM_STEPS 38
static Vector3 GL_SampleSection(const LiquidMeshTubeSample *row, int steps, float u,
                                float h1, float h2, float *radius)
{
    float x = Clamp(u, 0.0f, 1.0f) * steps;
    int k = (int)x;
    if (k >= steps) k = steps - 1;
    const LiquidMeshTubeSample *a = &row[k], *b = &row[k + 1];
    float rx = Lerp(a->radiusX, b->radiusX, x - k);
    float ry = Lerp(a->radiusY, b->radiusY, x - k);
    *radius = fminf(*radius, 0.95f * fminf(rx, ry));
    Vector3 fwd, right, up;
    GL_ComputeBasis(Vector3Subtract(b->pos, a->pos), &fwd, &right, &up);
    float angle = h1 * 2.0f * PI;
    float radial = sqrtf(h2);
    Vector3 p = Vector3Lerp(a->pos, b->pos, x - k);
    p = Vector3Add(p, Vector3Scale(right, cosf(angle) * radial * (rx - *radius)));
    return Vector3Add(p, Vector3Scale(up, sinf(angle) * radial * (ry - *radius)));
}

static bool GL_HasSharedWake(const GuidedLiquidInstance *inst)
{
    const VFX_GuidedLiquidConfig *cfg = &inst->cfg;
    return cfg->renderBackend == VFX_LIQUID_BACKEND_SSF &&
           cfg->liquidProfile == LIQUID_MOTION_WATER &&
           inst->age >= cfg->emergeDuration + cfg->hoverDuration &&
           (cfg->emissionShape == VFX_LIQUID_SHAPE_RING ||
            cfg->emissionShape == VFX_LIQUID_SHAPE_CYLINDER ||
            cfg->emissionShape == VFX_LIQUID_SHAPE_HELIX);
}

/* Thin rupturing films cannot be reconstructed as a second solid SSF
 * envelope. Share the crown and its detached drops at the contact point.
 * Puddles, viscous media and casts without a crown retain particle settling. */
static bool GL_SharedCrown(const VFX_GuidedLiquidConfig *cfg)
{
    return cfg->renderBackend == VFX_LIQUID_BACKEND_SSF && cfg->impactCrown &&
           cfg->liquidProfile == LIQUID_MOTION_WATER &&
           cfg->impactMode != VFX_LIQUID_IMPACT_EXPANDING_PUDDLE;
}

static int GuidedLiquid_EvaluateSamples(const GuidedLiquidInstance *inst,
                                        AnalyticFlowSample *outSamples,
                                        int maxSamples,
                                        Vector3 *outCenter,
                                        float *outBodyRadius)
{
    const VFX_GuidedLiquidConfig *cfg = &inst->cfg;
    int count = 0, splashCount = 0;
    float emitR = 0.42f, dropR = 0.135f;
    GL_ResolveCountsAndRadii(cfg, &count, &emitR, &dropR, &splashCount);

    Vector3 dir = Vector3Subtract(cfg->target, cfg->source);
    Vector3 fwd, right, up;
    GL_ComputeBasis(dir, &fwd, &right, &up);

    float emergeT = fmaxf(0.0f, cfg->emergeDuration);
    float hoverT = fmaxf(0.0f, cfg->hoverDuration);
    float launchT = emergeT + hoverT;
    float stagger = fmaxf(0.0f, cfg->launchStaggerDelay);
    if (cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM && stagger < 0.15f) stagger = 0.32f;

    float cohesion = (cfg->cohesionScale > 0.05f) ? cfg->cohesionScale : 1.0f;
    float cohesionScale = 1.0f / Clamp(cohesion, 0.4f, 2.2f);
    float travelT = fmaxf(inst->travelTime, 0.08f);
    float coneRad = cfg->coneAngleDeg * DEG2RAD;

    bool sheetImpact = inst->impactSheetCount > 0;
    if (sheetImpact && inst->age >= inst->impactTime + stagger) return 0;
    float targetY = 0.0f, sourceY = 0.0f;
    if (!sheetImpact && inst->age - launchT >= travelT)
        targetY = GL_GroundY(cfg->target.x, cfg->target.z, cfg->target.y);
    if (cfg->spawnMode == VFX_LIQUID_SPAWN_GROUND_GUSH && inst->age < emergeT + stagger)
        sourceY = GL_GroundY(cfg->source.x, cfg->source.z, cfg->source.y - 1.0f);
    float head = Clamp((inst->age - launchT) / travelT, 0.0f, 1.0f);
    float tail = Clamp((inst->age - launchT - stagger) / travelT, 0.0f, 1.0f);
    float shapeR = emitR * cohesionScale;
    bool guided = cfg->renderBackend == VFX_LIQUID_BACKEND_MESH ||
                  cfg->renderBackend == VFX_LIQUID_BACKEND_SSF;
    bool ring = guided && stagger == 0.0f && cfg->emissionShape == VFX_LIQUID_SHAPE_RING;
    bool stream = guided && cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM && head > tail &&
                  (cfg->emissionShape == VFX_LIQUID_SHAPE_HELIX ||
                   cfg->emissionShape == VFX_LIQUID_SHAPE_CYLINDER);
    int strands = cfg->emissionShape == VFX_LIQUID_SHAPE_HELIX ? 2 : 1;
    LiquidMeshTubeSample sections[2][GL_STREAM_STEPS + 1];
    Vector3 burstSpine = {0};
    if (ring && inst->age >= launchT && inst->age - launchT <= travelT) {
        GLMeshRingCtx ctx = GL_FlightRing(cfg, head, inst->age, fwd, right, up, shapeR, dropR, 0.0f);
        for (int k = 0; k <= GL_STREAM_STEPS; ++k)
            sections[0][k] = GLMesh_EvalRingTorus((float)k / GL_STREAM_STEPS, &ctx);
    } else if (stream) {
        for (int h = 0; h < strands; ++h) {
            GLMeshBodyCtx ctx = GL_StreamBody(cfg, inst->age, tail, head, fwd, right, up, shapeR, h);
            for (int k = 0; k <= GL_STREAM_STEPS; ++k)
                sections[h][k] = GLMesh_EvalMainBody((float)k / GL_STREAM_STEPS, &ctx);
        }
    } else if (stagger == 0.0f) {
        burstSpine = GL_SpinePos(cfg, head, inst->age, fwd, right, up);
    }

    Vector3 accumPos = {0};
    int activeCount = 0;
    int written = 0;

    for (int i = 0; i < count && written < maxSamples; ++i) {
        float iDelay = ((float)i / (float)count) * stagger;
        float tLocal = inst->age - iDelay;
        if (tLocal < 0.0f) break;
        if (sheetImpact && tLocal >= inst->impactTime) continue;
        float h0 = AnalyticFlow_HaltonSeed(i, 0);
        float h1 = AnalyticFlow_HaltonSeed(i, 1);
        float h2 = AnalyticFlow_HaltonSeed(i, 2);

        float sizeVar = 1.0f + (h2 - 0.5f) * 2.0f * Clamp(cfg->blobVariation, 0.0f, 0.75f);
        float r = dropR * Clamp(sizeVar, 0.55f, 1.45f);
        Vector3 baseOff = {0};
        if (tLocal < launchT || (!(ring || stream) && tLocal - launchT <= travelT))
            baseOff = GL_ShapeOffset(cfg->emissionShape, h0, h1, h2,
                                     shapeR, cfg->emissionInnerRadius, fwd, right, up);

        Vector3 pos = cfg->source;
        float alpha = 1.0f;
        float u = 0.0f;

        if (tLocal < emergeT && emergeT > 1e-3f) {
            float e = GL_SmoothStep(0.0f, emergeT, tLocal);
            if (cfg->spawnMode == VFX_LIQUID_SPAWN_ORBITAL_CONVERGE) {
                float orbitAng = h0 * 2.0f * PI + (1.0f - e) * 4.5f;
                float orbitR = Lerp(emitR * 2.2f, emitR * 0.55f, e);
                pos = Vector3Add(cfg->source,
                                 Vector3Add(Vector3Scale(right, cosf(orbitAng) * orbitR),
                                            Vector3Scale(up, sinf(orbitAng) * orbitR)));
            } else if (cfg->spawnMode == VFX_LIQUID_SPAWN_GROUND_GUSH) {
                float gy = sourceY;
                Vector3 gPos = {cfg->source.x + baseOff.x * 0.5f, gy, cfg->source.z + baseOff.z * 0.5f};
                pos = Vector3Lerp(gPos, Vector3Add(cfg->source, baseOff), e);
            } else if (cfg->spawnMode == VFX_LIQUID_SPAWN_SURROUND_RING) {
                float ang = h0 * 2.0f * PI;
                Vector3 ringP = Vector3Add(cfg->source,
                                           Vector3Add(Vector3Scale(right, cosf(ang) * emitR * 1.4f),
                                                      Vector3Scale(fwd, sinf(ang) * emitR * 1.4f)));
                pos = Vector3Lerp(ringP, Vector3Add(cfg->source, baseOff), e);
            } else {
                pos = Vector3Add(cfg->source, Vector3Scale(baseOff, e));
            }
            r *= Lerp(0.35f, 1.0f, e);
        } else if (tLocal < launchT) {
            float spin = (tLocal - emergeT) * cfg->swirlSpeed * 0.5f;
            float cs = cosf(spin), sn = sinf(spin);
            Vector3 spun = Vector3Add(Vector3Scale(right, Vector3DotProduct(baseOff, right) * cs - Vector3DotProduct(baseOff, up) * sn),
                                      Vector3Add(Vector3Scale(up, Vector3DotProduct(baseOff, right) * sn + Vector3DotProduct(baseOff, up) * cs),
                                                 Vector3Scale(fwd, Vector3DotProduct(baseOff, fwd))));
            pos = Vector3Add(cfg->source, spun);
        } else {
            float flightAge = tLocal - launchT;
            u = flightAge / travelT;
            if (flightAge <= travelT && (ring || stream)) {
                float sectionU = ring ? h0 : (u - tail) / (head - tail);
                pos = GL_SampleSection(sections[i % strands], GL_STREAM_STEPS, sectionU,
                                       h1, h2, &r);
            } else if (flightAge <= travelT) {
                Vector3 spine = stagger == 0.0f ? burstSpine : GL_SpinePos(cfg, u, inst->age, fwd, right, up);
                bool disc = guided && cfg->emissionShape == VFX_LIQUID_SHAPE_DISC && stagger == 0.0f;
                float spin = u * cfg->swirlSpeed + inst->age * (disc ? 3.3f : 2.6f + h2 * 1.4f);
                float cs = cosf(spin), sn = sinf(spin);
                float bx = Vector3DotProduct(baseOff, right);
                float by = Vector3DotProduct(baseOff, up);
                float bz = Vector3DotProduct(baseOff, fwd);
                float breath = 1.0f + 0.08f * sinf(inst->age * 8.0f + h1 * 9.0f);
                float squeeze = GL_TransverseScale(cfg, u, breath);
                if (cfg->spawnMode == VFX_LIQUID_SPAWN_CONE_SPRAY) {
                    squeeze += u * tanf(coneRad) * 1.4f;
                }
                Vector3 off = Vector3Add(Vector3Scale(right, (bx * cs - by * sn) * squeeze),
                                         Vector3Add(Vector3Scale(up, (bx * sn + by * cs) * squeeze),
                                                    Vector3Scale(fwd, bz * (1.0f + 0.45f * u))));
                pos = Vector3Add(spine, off);

                // Subtle tail elongation along flight direction
                if (cfg->arcVariation > 0.01f) {
                    pos.y += (h1 - 0.5f) * cfg->arcVariation * sinf(u * PI) * 0.6f;
                }
            } else {
                // Post-impact phase for primary droplets
                float impAge = flightAge - travelT;
                float fade = 1.0f - GL_SmoothStep(0.35f, 1.35f, impAge);
                if (fade <= 0.02f) continue;

                float gy = targetY;
                float ang = h0 * 2.0f * PI + impAge * ((cfg->impactMode == VFX_LIQUID_IMPACT_VORTEX_MAELSTROM) ? 6.5f : 0.8f);
                float wetR = fmaxf(cfg->wetRadius, 1.0f);

                if (cfg->impactMode == VFX_LIQUID_IMPACT_EXPANDING_PUDDLE) {
                    float rad = Lerp(emitR * 0.4f, wetR * sqrtf(h1), GL_SmoothStep(0.0f, 0.8f, impAge));
                    pos = (Vector3){cfg->target.x + cosf(ang) * rad, gy + r * 0.45f, cfg->target.z + sinf(ang) * rad};
                    r *= Lerp(1.0f, 1.25f, GL_SmoothStep(0.0f, 0.4f, impAge)) * fade;
                } else if (cfg->impactMode == VFX_LIQUID_IMPACT_VORTEX_MAELSTROM) {
                    float rad = Lerp(emitR * 0.5f, wetR * 0.9f * sqrtf(h1), GL_SmoothStep(0.0f, 0.6f, impAge));
                    float lift = (1.0f - h1) * 0.85f * fade;
                    pos = (Vector3){cfg->target.x + cosf(ang) * rad, gy + r * 0.55f + lift, cfg->target.z + sinf(ang) * rad};
                    r *= fade;
                } else if (cfg->impactMode == VFX_LIQUID_IMPACT_DELUGE_CASCADE) {
                    float rad = wetR * 0.85f * sqrtf(h1);
                    float dropH = fmaxf(0.0f, 2.2f * (1.0f - impAge * 1.6f) + h2 * 0.8f);
                    pos = (Vector3){cfg->target.x + cosf(ang) * rad, gy + r * 0.5f + dropH, cfg->target.z + sinf(ang) * rad};
                    r *= fade;
                } else if (cfg->impactMode == VFX_LIQUID_IMPACT_PIERCING_DRILL) {
                    float rad = emitR * (0.4f + impAge * 1.4f) * h1;
                    pos = (Vector3){cfg->target.x + cosf(ang * 2.0f) * rad, gy + r * 0.5f + (1.0f - impAge) * 0.35f, cfg->target.z + sinf(ang * 2.0f) * rad};
                    r *= fade;
                } else {
                    // Physical ballistic impact splash + exponential ground-friction pool
                    float angJit = ang + (h2 - 0.5f) * 1.1f;
                    float fwdPush = cfg->travelSpeed * 0.22f * (0.3f + 0.7f * h2);
                    float vRad = cfg->splashVelocity * (0.20f + 0.80f * h1);
                    float vx = fwd.x * fwdPush + cosf(angJit) * vRad;
                    float vz = fwd.z * fwdPush + sinf(angJit) * vRad;
                    float vUp = cfg->splashVelocity * ((cfg->impactMode == VFX_LIQUID_IMPACT_EXPLOSIVE_BURST) ? 0.95f : 0.70f) * (0.15f + 0.65f * h2);
                    float g = 9.81f * fmaxf(cfg->gravityScale, 0.25f);
                    float yBallistic = gy + r * 0.42f + vUp * impAge - 0.5f * g * impAge * impAge;
                    float tHit = (2.0f * vUp) / g;

                    if (impAge > tHit && yBallistic <= gy + r * 0.42f) {
                        // Ground-sliding puddle with exponential friction deceleration
                        float poolAge = impAge - tHit;
                        float poolFade = 1.0f - GL_SmoothStep(0.25f, 1.25f, poolAge);
                        if (poolFade <= 0.02f) continue;
                        float slideT = tHit + (1.0f - expf(-3.0f * poolAge)) / 3.0f;
                        pos = (Vector3){cfg->target.x + vx * slideT,
                                        gy + r * 0.35f,
                                        cfg->target.z + vz * slideT};
                        r *= Lerp(1.0f, 1.20f, GL_SmoothStep(0.0f, 0.4f, poolAge)) * poolFade;
                        alpha = poolFade;
                    } else {
                        pos = (Vector3){cfg->target.x + vx * impAge,
                                        yBallistic,
                                        cfg->target.z + vz * impAge};
                        r *= fade;
                        alpha = fade;
                    }
                }
                if (cfg->impactMode != VFX_LIQUID_IMPACT_SPLASH_CROWN &&
                    cfg->impactMode != VFX_LIQUID_IMPACT_EXPLOSIVE_BURST) {
                    alpha = fade;
                }
            }
        }

        // Prevent dipping below ground during flight
        float gy = GL_GroundY(pos.x, pos.z, pos.y - 1.0f);
        if (pos.y < gy + r * 0.42f) pos.y = gy + r * 0.42f;

        outSamples[written++] = (AnalyticFlowSample){
            .position = pos,
            .velocity = fwd,
            .radius = r,
            .alpha = alpha,
            .u = u,
            .active = true
        };
        accumPos = Vector3Add(accumPos, pos);
        activeCount++;
    }

    // Worthington crown splash droplets on impact
    if (!sheetImpact && cfg->impactCrown && splashCount > 0 && inst->age >= inst->impactTime) {
        float splashAge = inst->age - inst->impactTime;
        float crownScale = fmaxf(emitR * 2.2f, cfg->wetRadius * 0.55f);
        int rem = maxSamples - written;
        if (rem > 0) {
            int crownN = AnalyticFlow_EvaluateCrownSplash(cfg->target, splashAge, crownScale,
                                                          (splashCount < rem) ? splashCount : rem,
                                                          &outSamples[written], rem);
            for (int k = 0; k < crownN; ++k) {
                if (outSamples[written + k].active) {
                    accumPos = Vector3Add(accumPos, outSamples[written + k].position);
                    activeCount++;
                }
            }
            written += crownN;
        }
    }

    if (outCenter) {
        *outCenter = (activeCount > 0)
                         ? Vector3Scale(accumPos, 1.0f / (float)activeCount)
                         : GL_SpinePos(cfg, Clamp((inst->age - launchT) / travelT, 0.0f, 1.0f),
                                       inst->age, fwd, right, up);
    }
    if (outBodyRadius) {
        *outBodyRadius = fmaxf(emitR * 1.4f, dropR * 3.0f);
    }
    return written;
}

/* Shadow, surface submission and fallback shadow passes often query the same
 * cast. The shared scratch buffer always holds the most recently sampled one. */
static int GL_ReadSamples(const GuidedLiquidInstance *inst, Vector3 *center, float *bodyR)
{
    static int handle, count;
    static float age, radius;
    static Vector3 mean;
    if (handle != inst->handle || age != inst->age) {
        count = GuidedLiquid_EvaluateSamples(inst, s_glEvalBuf, GUIDED_LIQUID_TOTAL_CAP, &mean, &radius);
        handle = inst->handle;
        age = inst->age;
    }
    *center = mean;
    *bodyR = radius;
    return count;
}

/* SSF must not reconstruct the crown a second time. Keep the shadow
 * proxies separate and follow the actual sheet, including delayed jets. */
#define GL_SHEET_SHADOW_COUNT 18
static int GL_SheetShadows(const GuidedLiquidInstance *inst, AnalyticFlowSample *out)
{
    int n = 0;
    float age = inst->age - inst->impactTime;
    for (int j = 0; j < inst->impactSheetCount; ++j) {
        const LiquidMeshSheetDesc *sheet = &inst->impactSheets[j];
        if (age < sheet->bornTime) continue;
        int steps = GL_SHEET_SHADOW_COUNT / inst->impactSheetCount;
        for (int k = 0; k < steps; ++k) {
            float u = ((float)k + 0.5f) / steps;
            LiquidMeshSheetSample p = LiquidMesh_EvalSheetPoint(sheet, u, 0.85f, age);
            if (!p.live) continue;
            float end = (age - p.born) / fmaxf(0.01f, p.flight);
            out[n++] = (AnalyticFlowSample){
                .position = p.pos, .active = true,
                .radius = 0.09f * p.weight * (1.0f - GL_SmoothStep(0.75f, 1.0f, end))
            };
        }
    }
    return n;
}

// ── Composition Entry Points ──────────────────────────────────────────────────

int VFX_ComposeGuidedLiquid(const VFX_GuidedLiquidConfig *cfg)
{
    VFX_GuidedLiquidConfig useCfg = cfg ? *cfg : VFX_GuidedLiquid_DefaultConfig();
    return VFX_ComposeGuidedLiquidEx(useCfg.source, useCfg.target, &useCfg);
}

int VFX_ComposeGuidedLiquidEx(Vector3 source, Vector3 target, const VFX_GuidedLiquidConfig *cfg)
{
    AnalyticFlow_InitSeeds();

    int slot = -1;
    int oldestSlot = 0;
    float maxAge = -1.0f;
    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        if (!s_glInstances[i].active) {
            slot = i;
            break;
        }
        if (s_glInstances[i].age > maxAge) {
            maxAge = s_glInstances[i].age;
            oldestSlot = i;
        }
    }
    if (slot < 0) slot = oldestSlot;

    VFX_GuidedLiquidConfig c = cfg ? *cfg : VFX_GuidedLiquid_DefaultConfig();
    c.source = source;
    c.target = target;

    float dist = Vector3Distance(source, target);
    float speed = (c.travelSpeed > 0.5f) ? c.travelSpeed : 12.0f;
    float travelTime = fmaxf(dist / speed, 0.12f);
    float stagger = (c.spawnMode == VFX_LIQUID_SPAWN_STREAM && c.launchStaggerDelay < 0.15f)
                        ? 0.32f
                        : fmaxf(0.0f, c.launchStaggerDelay);
    float launchT = fmaxf(0.0f, c.emergeDuration) + fmaxf(0.0f, c.hoverDuration);
    float impactTime = launchT + travelTime;
    float totalDuration = impactTime + stagger + 1.55f;

    GuidedLiquidInstance *inst = &s_glInstances[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active = true;
    inst->handle = s_glNextHandle++;
    inst->cfg = c;
    inst->age = 0.0f;
    inst->travelTime = travelTime;
    inst->impactTime = impactTime;
    inst->totalDuration = totalDuration;
    inst->material = GL_BuildMaterial(&c);
    inst->cfg.liquidBodyColor = inst->material.body;
    inst->cfg.liquidGlowColor = inst->material.glow;
    inst->cfg.liquidFoamColor = inst->material.soft;

    return inst->handle;
}

int VFX_ComposeGuidedLiquidPreset(Vector3 source, Vector3 target, VFX_GuidedLiquidPreset preset)
{
    VFX_GuidedLiquidConfig cfg = VFX_GuidedLiquid_PresetConfig(preset);
    return VFX_ComposeGuidedLiquidEx(source, target, &cfg);
}

int VFX_ComposeGuidedLiquidScaled(Vector3 source, Vector3 target, VFX_GuidedLiquidPreset preset, float scale)
{
    VFX_GuidedLiquidConfig cfg = VFX_GuidedLiquid_PresetConfig(preset);
    float s = Clamp(scale, 0.25f, 4.0f);
    cfg.emissionRadius *= s;
    cfg.emissionInnerRadius *= s;
    cfg.dropletRadius *= s;
    cfg.arcHeight *= s;
    cfg.guideRadius *= s;
    cfg.wetRadius *= s;
    return VFX_ComposeGuidedLiquidEx(source, target, &cfg);
}

void VFX_KillGuidedLiquid(int handle)
{
    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        if (s_glInstances[i].active && s_glInstances[i].handle == handle) {
            s_glInstances[i].active = false;
        }
    }
}

bool VFX_GuidedLiquid_IsAnyActive(void)
{
    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        if (s_glInstances[i].active) return true;
    }
    return false;
}

// ── Lifecycle Hooks (Update / Draw3D / SubmitSurface / ShadowPass) ───────────

static void GL_PushImpactSheet(GuidedLiquidInstance *inst, LiquidMeshSheetMode mode,
                               Vector3 origin, Vector3 fwd, float rotRad,
                               float radiusOrLen, float spreadSpeed, float upSpeed,
                               float arcSpanRad, float drift, float gravity,
                               float bornTime, int seedOffset)
{
    if (!inst || inst->impactSheetCount >= GUIDED_LIQUID_MAX_IMPACT_SHEETS) return;
    float fl = hypotf(fwd.x, fwd.z);
    Vector3 hFwd = (fl > 1e-4f) ? (Vector3){fwd.x / fl, 0.0f, fwd.z / fl} : (Vector3){1.0f, 0.0f, 0.0f};
    Vector3 hRight = {-hFwd.z, 0.0f, hFwd.x};
    Vector3 sheetFwd = Vector3Add(Vector3Scale(hFwd, cosf(rotRad)), Vector3Scale(hRight, sinf(rotRad)));
    int idx = inst->impactSheetCount++;
    inst->impactSheets[idx] = (LiquidMeshSheetDesc){
        .mode = mode,
        .origin = origin,
        .forward = sheetFwd,
        .surfaceNormal = (Vector3){0.0f, 1.0f, 0.0f},
        .rollRad = 0.0f,
        .radiusOrLen = radiusOrLen,
        .spreadSpeed = spreadSpeed,
        .upSpeed = upSpeed,
        .arcSpanRad = arcSpanRad,
        .driftOrDur = drift,
        .gravity = gravity,
        .bornTime = bornTime,
        .profileRow = (int)((unsigned int)(inst->handle * 19 + seedOffset * 11) & 63u)
    };
}

static void GL_BuildImpactSheetsAndDroplets(GuidedLiquidInstance *inst, Vector3 impPt,
                                            Vector3 fwd, bool hitWater)
{
    const VFX_GuidedLiquidConfig *cfg = &inst->cfg;
    float emitR = (cfg->emissionRadius > 0.02f) ? cfg->emissionRadius : 0.42f;
    float wetR = fmaxf(cfg->wetRadius, fmaxf(emitR * 2.2f, 1.15f));
    float radGain = Clamp(wetR / 1.80f, 0.48f, 2.25f);
    float spdScale = Clamp(cfg->splashVelocity / 4.2f, 0.65f, 2.0f);
    float k = sqrtf(spdScale);
    float grav = 9.81f * fmaxf(cfg->gravityScale, 0.45f);
    float drift = Clamp(cfg->travelSpeed * 0.06f, 0.0f, 1.15f);
    float amountScale = Clamp((cfg->splashDropletCount > 0 ? (float)cfg->splashDropletCount : 72.0f) / 72.0f,
                              0.45f, 1.65f);

    inst->impactSheetCount = 0;
    int densities[GUIDED_LIQUID_MAX_IMPACT_SHEETS] = {0};

    if (cfg->impactMode == VFX_LIQUID_IMPACT_VORTEX_MAELSTROM ||
        cfg->impactMode == VFX_LIQUID_IMPACT_PIERCING_DRILL) {
        bool isDrill = (cfg->impactMode == VFX_LIQUID_IMPACT_PIERCING_DRILL);
        GL_PushImpactSheet(inst, LIQUID_SHEET_RADIAL_CROWN, impPt, fwd, 0.0f,
                           (isDrill ? 0.24f : 0.34f) * radGain,
                           (isDrill ? 1.55f : 2.25f) * radGain * k,
                           (isDrill ? 4.95f : 4.35f) * k,
                           2.0f * PI, drift * 0.25f, grav, 0.0f, 1);
        densities[0] = 44;
        GL_PushImpactSheet(inst, LIQUID_SHEET_REBOUND_JET, impPt, fwd, 0.42f,
                           (isDrill ? 0.12f : 0.16f) * radGain,
                           (isDrill ? 0.48f : 0.72f) * radGain * k,
                           (isDrill ? 5.60f : 4.85f) * k,
                           2.0f * PI, drift * 0.15f, grav, 0.115f * k, 2);
        densities[1] = 24;
    } else if (cfg->impactMode == VFX_LIQUID_IMPACT_EXPANDING_PUDDLE) {
        GL_PushImpactSheet(inst, LIQUID_SHEET_OUTER_SPLASH, impPt, fwd, 0.0f,
                           0.42f * radGain, 3.65f * radGain * k, 2.35f * k,
                           2.0f * PI, drift * 0.65f, grav, 0.0f, 1);
        densities[0] = 42;
        GL_PushImpactSheet(inst, LIQUID_SHEET_RADIAL_CROWN, impPt, fwd, 0.55f,
                           0.28f * radGain, 2.45f * radGain * k, 2.95f * k,
                           2.0f * PI, drift * 0.45f, grav, 0.028f, 2);
        densities[1] = 26;
    } else {
        /* Splash Crown / Explosive Burst / Deluge Cascade — Thuy-Anh 4-layer Worthington sequence */
        bool isBurst = (cfg->impactMode == VFX_LIQUID_IMPACT_EXPLOSIVE_BURST);
        bool isWhip  = (cfg->preset == VFX_LIQUID_PRESET_WHIP_LASH);
        float burstUp = isBurst ? 1.18f : 1.0f;
        float burstSpd = isBurst ? 1.24f : 1.0f;
        if (isWhip) {
            /* Forward sweeping twin lash curtains on whip impact */
            float cutLen = Clamp(wetR * 1.45f, 1.4f, 4.2f);
            float sweepDur = 0.22f;
            Vector3 hFwd = (hypotf(fwd.x, fwd.z) > 1e-4f)
                ? Vector3Normalize((Vector3){fwd.x, 0.0f, fwd.z})
                : (Vector3){1.0f, 0.0f, 0.0f};
            Vector3 startP = Vector3Subtract(impPt, Vector3Scale(hFwd, cutLen * 0.35f));
            GL_PushImpactSheet(inst, LIQUID_SHEET_SLASH_LEFT, startP, hFwd, 0.0f,
                               cutLen, 2.05f * k, 4.45f * k, 0.48f, sweepDur, grav, 0.0f, 1);
            densities[0] = 52;
            GL_PushImpactSheet(inst, LIQUID_SHEET_SLASH_RIGHT, startP, hFwd, 0.0f,
                               cutLen, 2.30f * k, 3.05f * k, 0.48f, sweepDur, grav, 0.0f, 2);
            densities[1] = 52;
            if (hitWater) {
                MapManager_AddWaterSlashWake(startP, hFwd, cutLen, 0.48f, sweepDur, spdScale);
            }
        } else {
            GL_PushImpactSheet(inst, LIQUID_SHEET_RADIAL_CROWN, impPt, fwd, 0.0f,
                               0.34f * radGain, 2.08f * radGain * k * burstSpd, 4.68f * k * burstUp,
                               2.0f * PI, drift * 0.55f, grav, 0.000f, 1);
            densities[0] = 54;
            GL_PushImpactSheet(inst, LIQUID_SHEET_OUTER_SPLASH, impPt, fwd, 0.61f,
                               0.40f * radGain, 3.35f * radGain * k * burstSpd, 2.95f * k * burstUp,
                               2.0f * PI, drift * 0.78f, grav, 0.021f, 2);
            densities[1] = 42;
            GL_PushImpactSheet(inst, LIQUID_SHEET_RADIAL_CROWN, impPt, fwd, 0.44f,
                               0.25f * radGain, 1.45f * radGain * k * burstSpd, 4.22f * k * burstUp,
                               2.0f * PI, drift * 0.45f, grav, 0.041f, 3);
            densities[2] = 28;
            GL_PushImpactSheet(inst, LIQUID_SHEET_REBOUND_JET, impPt, fwd, 0.33f,
                               0.14f * radGain, 0.58f * radGain * k, 5.10f * k * burstUp,
                               2.0f * PI, drift * 0.30f, grav, 0.145f * k, 4);
            densities[3] = 22;
        }
    }

    for (int s = 0; s < inst->impactSheetCount; ++s) {
        if (densities[s] > 0) {
            LiquidDroplets_SpawnFromSheet(&inst->impactSheets[s], 0.0f,
                                          densities[s], amountScale, true, hitWater);
        }
    }
}

void VC_GuidedLiquid_Update(float dt)
{
    if (s_glLiveInit && s_glLiveConfig.preset != s_glLastLivePreset) {
        if (s_glLiveConfig.preset != VFX_LIQUID_PRESET_CUSTOM) {
            VFX_GuidedLiquid_ApplyPreset(&s_glLiveConfig, s_glLiveConfig.preset);
        } else {
            s_glLastLivePreset = VFX_LIQUID_PRESET_CUSTOM;
        }
    }
    if (dt <= 0.0f) return;
    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        GuidedLiquidInstance *inst = &s_glInstances[i];
        if (!inst->active) continue;
        inst->age += dt;

        const VFX_GuidedLiquidConfig *cfg = &inst->cfg;
        float launchT = fmaxf(0.0f, cfg->emergeDuration) + fmaxf(0.0f, cfg->hoverDuration);
        float travelT = fmaxf(inst->travelTime, 0.08f);
        float stagger = (cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM && cfg->launchStaggerDelay < 0.15f)
                            ? 0.32f
                            : fmaxf(0.0f, cfg->launchStaggerDelay);
        Vector3 dir = Vector3Subtract(cfg->target, cfg->source);
        Vector3 fwd, right, up;
        GL_ComputeBasis(dir, &fwd, &right, &up);

        // Flight wake interaction with river/stream SWE water surface + Mesh droplet shedding
        if (inst->age >= launchT && inst->age < inst->impactTime + stagger) {
            float u = Clamp((inst->age - launchT) / travelT, 0.0f, 1.0f);
            Vector3 spine = GL_SpinePos(cfg, u, inst->age, fwd, right, up);
            float waterY = 0.0f, waterDepth = 0.0f;
            float emitR = (cfg->emissionRadius > 0.02f) ? cfg->emissionRadius : 0.42f;
            if (MapManager_GetWaterInfoAt(spine.x, spine.z, &waterY, &waterDepth) &&
                waterDepth > 0.01f) {
                if (cfg->renderBackend == VFX_LIQUID_BACKEND_MESH) {
                    MapManager_SetWaterShadowSpot(1 + (i % 3), spine, fmaxf(emitR * 1.9f, 0.65f), 0.42f);
                }
                if (spine.y - emitR <= waterY + 0.65f) {
                    Vector3 vel = Vector3Scale(fwd, fmaxf(cfg->travelSpeed, 4.0f));
                    MapManager_SetWaterInteractor((Vector3){spine.x, waterY, spine.z},
                                                  vel, fmaxf(emitR * 1.6f, 0.55f));
                    if (inst->age - inst->lastRippleAge >= 0.09f) {
                        inst->lastRippleAge = inst->age;
                        MapManager_AddWaterWake((Vector3){spine.x, waterY, spine.z}, vel, 1.05f);
                    }
                }
            }

            if ((cfg->renderBackend == VFX_LIQUID_BACKEND_MESH || GL_SharedCrown(cfg)) && inst->age < inst->impactTime) {
                inst->shedAccum += dt;
                if (inst->shedAccum >= 0.030f) {
                    inst->shedAccum -= 0.030f;
                    Vector3 pNext = GL_SpinePos(cfg, Clamp(u + 0.04f, 0.0f, 1.0f), inst->age, fwd, right, up);
                    Vector3 tanDir = Vector3Subtract(pNext, spine);
                    float tanLen = Vector3Length(tanDir);
                    Vector3 flowVel = (tanLen > 1e-4f)
                        ? Vector3Scale(tanDir, fmaxf(cfg->travelSpeed, 5.0f) / tanLen)
                        : Vector3Scale(fwd, fmaxf(cfg->travelSpeed, 5.0f));
                    float dropScale = Clamp(emitR * 1.85f, 0.65f, 1.55f);
                    int shedCount = (cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM ||
                                     cfg->spawnMode == VFX_LIQUID_SPAWN_CONE_SPRAY) ? 8 : 6;
                    LiquidDroplets_SpawnStreamShed(spine, flowVel, fmaxf(emitR * 0.72f, 0.18f),
                                                   shedCount, dropScale);
                }
            }
        }

        // One-shot impact: ground wetting/absorption + river SWE shockwave + Mesh droplet splash
        if (!inst->impactTriggered && inst->age >= inst->impactTime) {
            inst->impactTriggered = true;
            float emitR = (cfg->emissionRadius > 0.02f) ? cfg->emissionRadius : 0.42f;
            float waterY = 0.0f, waterDepth = 0.0f;
            bool hitWater = MapManager_GetWaterInfoAt(cfg->target.x, cfg->target.z, &waterY, &waterDepth) &&
                            waterDepth > 0.01f;

            if (cfg->renderBackend == VFX_LIQUID_BACKEND_MESH || GL_SharedCrown(cfg)) {
                float surfY = hitWater ? waterY : GL_GroundY(cfg->target.x, cfg->target.z, cfg->target.y);
                Vector3 impPt = {cfg->target.x, surfY, cfg->target.z};
                GL_BuildImpactSheetsAndDroplets(inst, impPt, fwd, hitWater);
            }

            if (hitWater) {
                float spdScale = Clamp(cfg->splashVelocity / 4.2f, 0.65f, 2.0f);
                if (cfg->preset != VFX_LIQUID_PRESET_WHIP_LASH || !inst->impactSheetCount) {
                    MapManager_AddWaterImpact((Vector3){cfg->target.x, waterY, cfg->target.z},
                                              fmaxf(emitR * 0.90f, 0.36f), spdScale);
                }
                Vector3 plungeVel = {fwd.x * 2.5f, -fmaxf(cfg->travelSpeed, 6.0f) * 0.65f, fwd.z * 2.5f};
                MapManager_SetWaterInteractor((Vector3){cfg->target.x, waterY, cfg->target.z},
                                              plungeVel, fmaxf(emitR * 2.2f, 0.95f));
            } else if (cfg->wetRadius > 0.05f) {
                Vector3 hitPt = cfg->target;
                Vector3 hitN = {0.0f, 1.0f, 0.0f};
                if (!MapManager_SampleGroundSurfaceAt(cfg->target.x, cfg->target.z, &hitPt, &hitN)) {
                    hitPt.y = GL_GroundY(cfg->target.x, cfg->target.z, cfg->target.y);
                }
                LiquidImpactEvent ev = {0};
                ev.hitPoint = hitPt;
                ev.hitNormal = hitN;
                ev.impulseDirection = fwd;
                ev.initialVelocity = Vector3Scale(fwd, fmaxf(cfg->travelSpeed, 4.0f));
                ev.force01 = 0.85f;
                ev.scale = fmaxf(cfg->wetRadius, 1.0f);
                ev.bodyColor = cfg->liquidBodyColor;
                ev.glowColor = cfg->liquidGlowColor;
                ev.softColor = cfg->liquidFoamColor;
                ev.externalBody = true;
                ev.motionProfile = (LiquidMotionProfile)Clamp((float)cfg->liquidProfile, 0.0f, 4.0f);
                LiquidImpact_SpawnWater(&ev);
            }
        }

        if (inst->age >= inst->totalDuration) {
            inst->active = false;
        }
    }
}

void VC_GuidedLiquid_SubmitSurface(void)
{
    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        const GuidedLiquidInstance *inst = &s_glInstances[i];
        if (!inst->active) continue;

        VFX_LiquidRenderBackend backend = inst->cfg.renderBackend;
        if (backend == VFX_LIQUID_BACKEND_METABALL3D ||
            backend == VFX_LIQUID_BACKEND_MESH) continue;

        Vector3 center = {0};
        float bodyR = 0.5f;
        int n = GL_ReadSamples(inst, &center, &bodyR);
        if (n <= 0) continue;

        int pCount = 0, splashCount = 0;
        float emitR = 0.42f, dropR = 0.135f;
        GL_ResolveCountsAndRadii(&inst->cfg, &pCount, &emitR, &dropR, &splashCount);

        LiquidSurface_BindMaterial(&inst->material);
        LiquidSurface_HintBody(center, bodyR);
        LiquidSurface_SetReconstructionRadius(fmaxf(0.14f, dropR * 1.85f));

        for (int k = 0; k < n; ++k) {
            const AnalyticFlowSample *s = &s_glEvalBuf[k];
            if (!s->active || s->radius <= 0.005f) continue;

            // In Hybrid mode, primary body uses Metaball 3D and splash/tail uses SSF
            if (backend == VFX_LIQUID_BACKEND_HYBRID && k < pCount && s->u <= 1.0f) {
                continue;
            }
            LiquidSurface_RegisterParticle(s->position, s->radius);
        }
    }
}

void VC_GuidedLiquid_Draw3D(Camera3D cam)
{
    (void)cam;
    bool drawSmartShadows = !EnvShadow_IsEnabled();

    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        const GuidedLiquidInstance *inst = &s_glInstances[i];
        if (!inst->active) continue;

        VFX_LiquidRenderBackend backend = inst->cfg.renderBackend;
        if (backend == VFX_LIQUID_BACKEND_MESH || inst->impactSheetCount > 0 || GL_HasSharedWake(inst)) {
            SceneTargets_RequestSceneSnapshot();
        }
        bool useMetaball = (backend == VFX_LIQUID_BACKEND_METABALL3D || backend == VFX_LIQUID_BACKEND_HYBRID);
        if (!useMetaball && !drawSmartShadows) continue;

        Vector3 center = {0};
        float bodyR = 0.5f;
        int n = GL_ReadSamples(inst, &center, &bodyR);
        if (drawSmartShadows && inst->impactSheetCount) {
            AnalyticFlowSample sheets[GL_SHEET_SHADOW_COUNT];
            int live = GL_SheetShadows(inst, sheets);
            if (live) {
                Vector3 origin = inst->impactSheets[0].origin;
                float reach = 0.0f;
                for (int k = 0; k < live; ++k) {
                    Vector3 delta = Vector3Subtract(sheets[k].position, origin);
                    reach = fmaxf(reach, delta.x * delta.x + delta.z * delta.z);
                }
                float radius = sqrtf(reach) * sqrtf((float)live / GL_SHEET_SHADOW_COUNT);
                origin.y += 0.02f;
                Environment_DrawSmartShadow(origin, ENV_SHAPE_SPHERE, radius, radius);
            }
        }
        if (n <= 0) continue;

        if (drawSmartShadows) {
            float gy = GL_GroundY(center.x, center.z, center.y - 1.0f);
            float h = fmaxf(0.0f, center.y - gy);
            float fade = 1.0f - Clamp((h - 1.5f) / 2.5f, 0.0f, 1.0f);
            if (fade > 0.05f) {
                float w = bodyR * (0.95f + h * 0.10f) * fade;
                Environment_DrawSmartShadow((Vector3){center.x, gy + 0.02f, center.z},
                                            ENV_SHAPE_SPHERE, w, bodyR * 0.85f * fade);
            }
        }

        if (!useMetaball) continue;

        int pCount = 0, splashCount = 0;
        float emitR = 0.42f, dropR = 0.135f;
        GL_ResolveCountsAndRadii(&inst->cfg, &pCount, &emitR, &dropR, &splashCount);

        float thresh = (inst->cfg.threshold > 0.1f) ? inst->cfg.threshold : 1.0f;
        LiquidMetaball3D_BeginBody(&inst->material, thresh);

        // If total samples exceed LIQUID_METABALL3D_MAX_BLOBS (64), stride evenly so shape & motion match 1:1
        int activeLimit = (backend == VFX_LIQUID_BACKEND_HYBRID) ? pCount : n;
        if (activeLimit > n) activeLimit = n;
        int stride = (activeLimit > LIQUID_METABALL3D_MAX_BLOBS)
                         ? ((activeLimit + LIQUID_METABALL3D_MAX_BLOBS - 1) / LIQUID_METABALL3D_MAX_BLOBS)
                         : 1;
        float rBoost = (stride > 1) ? Clamp(powf((float)stride, 0.34f), 1.0f, 3.0f) : 1.0f;

        int submitted = 0;
        for (int k = 0; k < activeLimit && submitted < LIQUID_METABALL3D_MAX_BLOBS; k += stride) {
            const AnalyticFlowSample *s = &s_glEvalBuf[k];
            if (!s->active || s->radius <= 0.005f) continue;
            if (backend == VFX_LIQUID_BACKEND_HYBRID && s->u > 1.0f) continue;
            LiquidMetaball3D_RegisterBlob(s->position, (s->radius * rBoost) / 0.443f);
            submitted++;
        }

        LiquidMetaball3D_EndBody();
    }
}

void VC_GuidedLiquid_DrawShadowPass(void)
{
    Shader depthShader = EnvShadow_GetDepthShader();
    if (depthShader.id == 0) return;

    static Mesh s_glShadowSphere = {0};
    static Material s_glShadowMat = {0};
    static bool s_glShadowReady = false;
    if (!s_glShadowReady) {
        s_glShadowSphere = GenMeshSphere(1.0f, 10, 8);
        s_glShadowMat = LoadMaterialDefault();
        s_glShadowReady = true;
    }
    s_glShadowMat.shader = depthShader;

    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        const GuidedLiquidInstance *inst = &s_glInstances[i];
        if (!inst->active) continue;

        Vector3 center = {0};
        float bodyR = 0.5f;
        int n = GL_ReadSamples(inst, &center, &bodyR);
        AnalyticFlowSample sheets[GL_SHEET_SHADOW_COUNT];
        int live = GL_SheetShadows(inst, sheets);
        int step = n > 24 ? n / 18 : 1;
        int flight = (n + step - 1) / step;
        for (int k = 0; k < flight + live; ++k) {
            const AnalyticFlowSample *s = k < flight ? &s_glEvalBuf[k * step] : &sheets[k - flight];
            if (!s->active || s->radius <= 0.01f) continue;
            float r = s->radius * 0.90f;
            Matrix xf = MatrixIdentity();
            xf.m0 = r; xf.m5 = r; xf.m10 = r;
            xf.m12 = s->position.x; xf.m13 = s->position.y; xf.m14 = s->position.z;
            DrawMesh(s_glShadowSphere, s_glShadowMat, xf);
        }
    }
}

// ── Sculpted 3D LiquidMesh Backend (VFX_LIQUID_BACKEND_MESH) ─────────────────

typedef struct {
    const VFX_GuidedLiquidConfig *cfg;
    Vector3 fwd, right, up;
    float age;
    float uTail, uHead;
    float orbitRadius;
    float width;
    float phaseOffset;
    float peelStrength;
} GLMeshFilamentCtx;

typedef struct {
    Vector3 source;
    Vector3 fwd, right, up;
    float groundY;
    float emitR;
    float progress;
    float age;
    float swirlSpeed;
    float phase;
    VFX_LiquidSpawnMode spawnMode;
} GLMeshEmergeCtx;

typedef struct {
    Vector3 center;
    float groundY;
    float radius;
    float height;
    float age;
    float fade;
    float phase;
    float turns;
    float tubeR;
    bool drillMode;
} GLMeshVortexCtx;

static void GL_ApplyMeshMaterialParams(const VFX_GuidedLiquidConfig *cfg)
{
    float ior = (cfg->ior > 1.05f) ? cfg->ior : 1.333f;
    if (cfg->liquidProfile == 1) { // Poison
        LiquidMesh_SetMaterialParams(0.68f, 0.09f, fmaxf(ior, 1.36f), 0.16f);
    } else if (cfg->liquidProfile == 2) { // Mud
        LiquidMesh_SetMaterialParams(0.04f, 0.42f, 1.42f, 0.0f);
    } else if (cfg->liquidProfile == 3) { // Lava
        LiquidMesh_SetMaterialParams(0.02f, 0.34f, 1.50f, 1.55f);
    } else if (cfg->liquidProfile == 4) { // Liquid Metal
        LiquidMesh_SetMaterialParams(0.05f, 0.06f, 2.65f, 0.0f);
    } else { // Clear glass-like dielectric water
        LiquidMesh_SetMaterialParams(0.92f, 0.055f, ior, 0.0f);
    }
}

static LiquidMeshTubeSample GLMesh_EvalMainBody(float u, void *userData)
{
    const GLMeshBodyCtx *c = (const GLMeshBodyCtx *)userData;
    float s = Lerp(c->uTail, c->uHead, u);
    Vector3 p = GL_SpinePos(c->cfg, s, c->age, c->fwd, c->right, c->up);

    // Local cross-section profile: sharp whip tail (u=0), bulbous leading surge (u=0.82), rounded nose (u=1)
    float tailEnv = powf(Clamp(u / 0.35f, 0.0f, 1.0f), 0.72f);
    float noseEnv = sqrtf(Clamp(1.0f - powf(Clamp((u - 0.80f) / 0.20f, 0.0f, 1.0f), 2.2f), 0.0f, 1.0f));
    float bodyEnv = c->isJet
                        ? (powf(Clamp(u / 0.14f, 0.0f, 1.0f), 0.55f) *
                           sqrtf(Clamp(1.0f - powf(Clamp((u - 0.88f) / 0.12f, 0.0f, 1.0f), 2.0f), 0.0f, 1.0f)))
                        : (tailEnv * noseEnv * (0.78f + 0.34f * sinf(u * PI)));

    float waveRip = 1.0f + 0.14f * sinf(u * 14.0f - c->age * 16.0f + c->helixPhase);

    if (c->helixRadius > 0.005f) {
        float ang = s * (4.0f * PI) + c->age * fmaxf(c->cfg->swirlSpeed * 0.75f, 4.0f) + c->helixPhase;
        float hr = c->helixRadius * (0.35f + 0.65f * sinf(u * PI));
        p = Vector3Add(p, Vector3Add(Vector3Scale(c->right, cosf(ang) * hr),
                                     Vector3Scale(c->up, sinf(ang) * hr)));
    }
    if (c->isConeStrand) {
        float dist = Vector3Distance(c->cfg->source, c->cfg->target);
        float spread = s * tanf(c->coneTilt) * fminf(dist * 0.42f, 2.2f);
        p = Vector3Add(p, Vector3Add(Vector3Scale(c->right, cosf(c->coneAng) * spread),
                                     Vector3Scale(c->up, sinf(c->coneAng) * spread)));
    }

    float gy = GL_GroundY(p.x, p.z, p.y - 1.0f);
    float rx = fmaxf(c->baseRx * bodyEnv * waveRip, 0.006f);
    float ry = fmaxf(c->baseRy * bodyEnv * waveRip, 0.006f);
    if (p.y < gy + ry * 0.5f) p.y = gy + ry * 0.5f;

    float foam = c->foamBase + (1.0f - u) * 0.22f + (c->isBlade ? 0.16f : 0.0f) +
                 0.10f * fmaxf(0.0f, sinf(u * 18.0f - c->age * 18.0f));
    float bank = c->isBlade ? (0.35f * sinf(s * PI * 2.0f)) : 0.0f;

    return (LiquidMeshTubeSample){
        .pos = p,
        .radiusX = rx,
        .radiusY = ry,
        .foam = Clamp(foam, 0.0f, 0.92f),
        .bank = bank
    };
}

static LiquidMeshTubeSample GLMesh_EvalFilament(float u, void *userData)
{
    const GLMeshFilamentCtx *c = (const GLMeshFilamentCtx *)userData;
    float s = Lerp(c->uTail, c->uHead, u);
    Vector3 p = GL_SpinePos(c->cfg, s, c->age, c->fwd, c->right, c->up);

    float spin = s * (5.2f * PI) - c->age * fmaxf(c->cfg->swirlSpeed * 0.85f, 5.5f) + c->phaseOffset;
    float peel = 1.0f + (1.0f - u) * c->peelStrength;
    float r = c->orbitRadius * peel * (0.45f + 0.55f * sinf(u * PI));
    p = Vector3Add(p, Vector3Add(Vector3Scale(c->right, cosf(spin) * r),
                                 Vector3Scale(c->up, sinf(spin) * r)));

    float gy = GL_GroundY(p.x, p.z, p.y - 1.0f);
    if (p.y < gy + 0.03f) p.y = gy + 0.03f;

    float taper = sinf(u * PI);
    float w = fmaxf(c->width * powf(fmaxf(taper, 0.0f), 0.72f), 0.003f);
    return (LiquidMeshTubeSample){
        .pos = p,
        .radiusX = w,
        .radiusY = w * 0.58f,
        .foam = Clamp(0.10f + 0.20f * (1.0f - u), 0.0f, 0.45f),
        .bank = 0.0f
    };
}

static LiquidMeshTubeSample GLMesh_EvalRingTorus(float u, void *userData)
{
    const GLMeshRingCtx *c = (const GLMeshRingCtx *)userData;
    float a = u * 2.0f * PI;
    float wob = 1.0f + 0.08f * sinf(a * 4.0f - c->age * 11.0f);
    float r = c->majorR * wob;
    Vector3 off = Vector3Add(Vector3Scale(c->right, cosf(a) * r),
                             Vector3Add(Vector3Scale(c->up, sinf(a) * r),
                                        Vector3Scale(c->fwd, sinf(a * 3.0f - c->age * 9.0f) * c->tubeR * 0.45f)));
    float tr = c->tubeR * (0.84f + 0.24f * sinf(a * 5.0f + c->age * 13.0f));
    return (LiquidMeshTubeSample){
        .pos = Vector3Add(c->center, off),
        .radiusX = tr,
        .radiusY = tr * 0.85f,
        .foam = Clamp(c->foam + 0.14f * sinf(a * 3.0f - c->age * 10.0f), 0.0f, 0.92f),
        .bank = 0.0f
    };
}

static LiquidMeshTubeSample GLMesh_EvalEmergeSwirl(float u, void *userData)
{
    const GLMeshEmergeCtx *c = (const GLMeshEmergeCtx *)userData;
    float spin = fmaxf(c->swirlSpeed, 5.0f);
    Vector3 p = c->source;
    float r = c->emitR * 0.22f * sinf(u * PI);

    if (c->spawnMode == VFX_LIQUID_SPAWN_GROUND_GUSH) {
        float ang = u * 2.6f * PI + c->age * spin * 0.7f + c->phase;
        float topY = Lerp(c->groundY + 0.15f, c->source.y + c->emitR * 0.35f, c->progress);
        float y = Lerp(c->groundY, topY, u);
        float rad = Lerp(c->emitR * 0.85f, c->emitR * 0.28f, u) * (0.6f + 0.4f * c->progress);
        p = (Vector3){
            c->source.x + cosf(ang) * rad,
            y,
            c->source.z + sinf(ang) * rad
        };
        r = c->emitR * Lerp(0.32f, 0.16f, u) * sinf(Clamp(u * 0.95f + 0.05f, 0.0f, 1.0f) * PI);
    } else if (c->spawnMode == VFX_LIQUID_SPAWN_SURROUND_RING) {
        float ang = u * 1.65f * PI + c->age * spin * 0.65f + c->phase;
        float rad = Lerp(c->emitR * 1.65f, c->emitR * 0.55f, c->progress) * (1.0f - 0.18f * u);
        p = Vector3Add(c->source,
                       Vector3Add(Vector3Scale(c->right, cosf(ang) * rad),
                                  Vector3Add(Vector3Scale(c->fwd, sinf(ang) * rad),
                                             Vector3Scale(c->up, sinf(u * PI) * c->emitR * 0.22f))));
        r = c->emitR * 0.20f * sinf(u * PI);
    } else {
        float ang = u * 2.2f * PI + c->age * spin * 0.75f + c->phase;
        float rad = Lerp(c->emitR * 1.85f, c->emitR * 0.32f, Clamp(c->progress * 0.7f + u * 0.45f, 0.0f, 1.0f));
        p = Vector3Add(c->source,
                       Vector3Add(Vector3Scale(c->right, cosf(ang) * rad),
                                  Vector3Add(Vector3Scale(c->up, sinf(ang) * rad),
                                             Vector3Scale(c->fwd, (u - 0.5f) * c->emitR * 0.85f))));
        r = c->emitR * 0.24f * sinf(u * PI);
    }

    return (LiquidMeshTubeSample){
        .pos = p,
        .radiusX = fmaxf(r * 0.68f, 0.005f),
        .radiusY = fmaxf(r * 0.54f, 0.005f),
        .foam = Clamp(0.08f + 0.16f * (1.0f - u), 0.0f, 0.38f),
        .bank = 0.0f
    };
}

static LiquidMeshTubeSample GLMesh_EvalImpactVortex(float u, void *userData)
{
    const GLMeshVortexCtx *c = (const GLMeshVortexCtx *)userData;
    float spin = c->drillMode ? 18.0f : 7.8f;
    float ang = u * c->turns * 2.0f * PI - c->age * spin + c->phase;
    float rad = c->drillMode
                    ? Lerp(c->radius * 0.22f, c->radius * 0.88f, powf(u, 0.8f))
                    : Lerp(c->radius * 0.96f, c->radius * 0.38f, u);
    float y = c->groundY + 0.05f + u * c->height;
    float env = sinf(u * PI);
    float w = fmaxf(c->tubeR * powf(fmaxf(env, 0.0f), 0.6f), 0.006f);
    return (LiquidMeshTubeSample){
        .pos = {c->center.x + cosf(ang) * rad, y, c->center.z + sinf(ang) * rad},
        .radiusX = w,
        .radiusY = w * (c->drillMode ? 0.55f : 0.78f),
        .foam = Clamp(0.24f + 0.44f * u, 0.0f, 0.92f),
        .bank = 0.0f
    };
}

typedef struct {
    Vector3 center, axis;
    float length, radiusX, radiusY, foam;
} GLMeshOrb;

static LiquidMeshTubeSample GLMesh_EvalOrb(float u, void *userData)
{
    const GLMeshOrb *orb = userData;
    float theta = u * PI;
    float ring = sinf(theta);
    return (LiquidMeshTubeSample){
        .pos = Vector3Add(orb->center, Vector3Scale(orb->axis, -orb->length * cosf(theta))),
        .radiusX = orb->radiusX * ring, .radiusY = orb->radiusY * ring,
        .foam = orb->foam
    };
}

void VC_GuidedLiquid_DrawRefraction(Camera3D cam)
{
    for (int i = 0; i < GUIDED_LIQUID_MAX_INSTANCES; ++i) {
        const GuidedLiquidInstance *inst = &s_glInstances[i];
        if (!inst->active) continue;
        const VFX_GuidedLiquidConfig *cfg = &inst->cfg;
        bool meshFlight = cfg->renderBackend == VFX_LIQUID_BACKEND_MESH;
        if (!meshFlight && !inst->impactSheetCount && !GL_HasSharedWake(inst)) continue;
        if (!LiquidMesh_Begin(cam, inst->age, inst->material.body,
                              inst->material.glow, inst->material.soft)) continue;
        GL_ApplyMeshMaterialParams(cfg);

        Vector3 dir = Vector3Subtract(cfg->target, cfg->source);
        float dist = Vector3Length(dir);
        Vector3 fwd, right, up;
        GL_ComputeBasis(dir, &fwd, &right, &up);

        float emitR, dropR;
        int count, splashCount;
        GL_ResolveCountsAndRadii(cfg, &count, &emitR, &dropR, &splashCount);
        float cohesion = cfg->cohesionScale > 0.05f ? cfg->cohesionScale : 1.0f;
        float shapeR = emitR / Clamp(cohesion, 0.4f, 2.2f);
        float emergeT = fmaxf(0.0f, cfg->emergeDuration);
        float hoverT = fmaxf(0.0f, cfg->hoverDuration);
        float launchT = emergeT + hoverT;
        float travelT = fmaxf(inst->travelTime, 0.10f);
        float stagger = (cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM && cfg->launchStaggerDelay < 0.15f)
                            ? 0.32f
                            : fmaxf(0.0f, cfg->launchStaggerDelay);
        float foamBase = Clamp(cfg->foamAmount * 0.24f, 0.02f, 0.22f);

        // ── Phase 1: Emerge & Hover gathering mesh ───────────────────────────
        if (meshFlight && launchT > 0.01f && inst->age < launchT + 0.14f) {
            float eProg = (emergeT > 0.01f) ? Clamp(inst->age / emergeT, 0.0f, 1.0f) : 1.0f;
            float eFade = (inst->age <= launchT)
                              ? GL_SmoothStep(0.0f, fmaxf(emergeT * 0.25f, 0.04f), inst->age)
                              : (1.0f - GL_SmoothStep(launchT, launchT + 0.14f, inst->age));
            if (eFade > 0.01f) {
                float srcGy = GL_GroundY(cfg->source.x, cfg->source.z, cfg->source.y - 1.0f);
                int strandCount = (cfg->spawnMode == VFX_LIQUID_SPAWN_GROUND_GUSH) ? 3 : 4;
                for (int s = 0; s < strandCount; ++s) {
                    GLMeshEmergeCtx eCtx = {
                        .source = cfg->source,
                        .fwd = fwd, .right = right, .up = up,
                        .groundY = srcGy,
                        .emitR = emitR,
                        .progress = eProg,
                        .age = inst->age,
                        .swirlSpeed = cfg->swirlSpeed,
                        .phase = (float)s * (2.0f * PI / (float)strandCount),
                        .spawnMode = cfg->spawnMode
                    };
                    LiquidMesh_DrawTube(24, 9, GLMesh_EvalEmergeSwirl, &eCtx,
                                        (s == 0) ? LIQUID_MESH_KIND_WATER_BODY : LIQUID_MESH_KIND_FOAMY_CREST,
                                        0.38f, up, inst->age, eFade);
                }
                if (cfg->emissionShape == VFX_LIQUID_SHAPE_RING) {
                    GLMeshRingCtx rCtx = {
                        .center = cfg->source,
                        .right = right, .up = up, .fwd = fwd,
                        .majorR = fmaxf(emitR * Lerp(1.25f, 0.85f, eProg), 0.22f),
                        .tubeR = fmaxf(emitR * 0.22f * eProg, 0.045f),
                        .age = inst->age,
                        .foam = foamBase + 0.12f
                    };
                    LiquidMesh_DrawTube(32, 10, GLMesh_EvalRingTorus, &rCtx,
                                        LIQUID_MESH_KIND_WATER_BODY, 0.35f, fwd, inst->age, eFade);
                }
            }
        }

        // ── Phase 2: Flight sculpted liquid body + peeling filaments ─────────
        float flightAge = inst->age - launchT;
        float tailLag = stagger > 0.0f
                            ? stagger / travelT
                            : Clamp((emitR * 3.1f) / fmaxf(dist, 1.5f), 0.20f, 0.48f);
        float uHead = Clamp(flightAge / travelT, 0.0f, 1.0f);
        float uTail = Clamp((flightAge - tailLag * travelT) / travelT, 0.0f, 1.0f);

        bool disc = cfg->emissionShape == VFX_LIQUID_SHAPE_DISC;
        bool orb = (disc || cfg->emissionShape == VFX_LIQUID_SHAPE_SPHERE) &&
                   cfg->spawnMode != VFX_LIQUID_SPAWN_CONE_SPRAY && stagger == 0.0f;
        if (meshFlight && orb && flightAge >= 0.0f && flightAge < travelT) {
            float coreR = (disc ? 0.70f : 0.65f) * shapeR;
            float transverse = shapeR * GL_TransverseScale(cfg, uHead, 1.0f);
            Vector3 refUp = up;
            if (disc) {
                float spin = uHead * cfg->swirlSpeed + inst->age * 3.3f;
                refUp = Vector3Subtract(Vector3Scale(up, cosf(spin)), Vector3Scale(right, sinf(spin)));
            }
            GLMeshOrb body = {
                .center = GL_SpinePos(cfg, uHead, inst->age, fwd, right, up),
                .axis = fwd,
                .length = coreR * (1.0f + 0.45f * uHead) + dropR,
                .radiusX = (disc ? transverse : 0.65f * transverse) + dropR,
                .radiusY = (disc ? 0.0f : 0.65f * transverse) + dropR,
                .foam = foamBase
            };
            LiquidMesh_DrawTube(24, 24, GLMesh_EvalOrb, &body, LIQUID_MESH_KIND_WATER_BODY,
                                0.066f, refUp, inst->age, 1.0f);
        } else if (!orb && (meshFlight || GL_HasSharedWake(inst)) && flightAge > 0.0f && uHead > uTail + 0.015f) {
            float flightFade = GL_SmoothStep(0.0f, 0.06f, flightAge) *
                               (1.0f - GL_SmoothStep(0.92f, 1.0f, uTail));

            if (meshFlight) {
                if (cfg->spawnMode == VFX_LIQUID_SPAWN_CONE_SPRAY) {
                    int jetCount = 6;
                    float coneRad = Clamp(cfg->coneAngleDeg * DEG2RAD, 0.08f, 1.15f);
                    for (int j = 0; j < jetCount; ++j) {
                        GLMeshBodyCtx bCtx = {
                            .cfg = cfg, .fwd = fwd, .right = right, .up = up,
                            .age = inst->age, .uTail = uTail, .uHead = uHead,
                            .baseRx = fmaxf(emitR * 0.34f, 0.055f),
                            .baseRy = fmaxf(emitR * 0.30f, 0.050f),
                            .helixPhase = (float)j * 1.15f,
                            .helixRadius = 0.0f,
                            .coneAng = (float)j * (2.0f * PI / (float)jetCount) + inst->age * 0.8f,
                            .coneTilt = coneRad * (0.55f + 0.45f * (float)(j & 1)),
                            .foamBase = foamBase + 0.08f,
                            .isJet = true, .isBlade = false, .isConeStrand = true
                        };
                        LiquidMesh_DrawTube(28, 8, GLMesh_EvalMainBody, &bCtx,
                                            (j % 2 == 0) ? LIQUID_MESH_KIND_WATER_BODY : LIQUID_MESH_KIND_FOAMY_CREST,
                                            0.45f, up, inst->age, flightFade);
                    }
                } else if (cfg->emissionShape == VFX_LIQUID_SHAPE_HELIX ||
                           cfg->emissionShape == VFX_LIQUID_SHAPE_CYLINDER) {
                    int strands = cfg->emissionShape == VFX_LIQUID_SHAPE_HELIX ? 2 : 1;
                    for (int h = 0; h < strands; ++h) {
                        GLMeshBodyCtx ctx = GL_StreamBody(cfg, inst->age, uTail, uHead, fwd, right, up, shapeR, h);
                        LiquidMesh_DrawTube(GL_STREAM_STEPS, strands == 2 ? 10 : 12, GLMesh_EvalMainBody, &ctx,
                                            LIQUID_MESH_KIND_WATER_BODY, 0.14f, up, inst->age, flightFade);
                    }
                } else if (cfg->emissionShape == VFX_LIQUID_SHAPE_RING) {
                    if (flightAge < travelT || stagger > 0.0f) {
                        GLMeshRingCtx ctx = GL_FlightRing(cfg, uHead, inst->age, fwd, right, up, shapeR, dropR, foamBase);
                        LiquidMesh_DrawTube(GL_STREAM_STEPS, 11, GLMesh_EvalRingTorus, &ctx,
                                            LIQUID_MESH_KIND_WATER_BODY, 0.12f, ctx.fwd, inst->age, flightFade);
                    }
                } else {
                    // Sphere / Disc main sculpted refractive body
                    bool isBlade = (cfg->emissionShape == VFX_LIQUID_SHAPE_DISC);
                    bool isJet = (cfg->trajectoryMode == VFX_LIQUID_TRAJ_JET_STREAM);
                    float rx = isBlade ? fmaxf(emitR * 1.15f, 0.22f)
                                       : (isJet ? fmaxf(emitR * 0.72f, 0.10f) : fmaxf(emitR * 0.78f, 0.14f));
                    float ry = isBlade ? fmaxf(emitR * 0.34f, 0.08f) : rx * 0.92f;
                    GLMeshBodyCtx bCtx = {
                        .cfg = cfg, .fwd = fwd, .right = right, .up = up,
                        .age = inst->age, .uTail = uTail, .uHead = uHead,
                        .baseRx = rx, .baseRy = ry,
                        .helixPhase = 0.0f, .helixRadius = 0.0f,
                        .foamBase = foamBase,
                        .isJet = isJet, .isBlade = isBlade, .isConeStrand = false
                    };
                    LiquidMesh_DrawTube(38, 12, GLMesh_EvalMainBody, &bCtx,
                                        LIQUID_MESH_KIND_WATER_BODY, 0.40f, up, inst->age, flightFade);
                }
            }

            // Delicate tearing water filaments peeling off the flight wake
            int filCount = cfg->spawnMode == VFX_LIQUID_SPAWN_CONE_SPRAY ? 2 : 3;
            for (int f = 0; f < filCount; ++f) {
                GLMeshFilamentCtx fCtx = {
                    .cfg = cfg, .fwd = fwd, .right = right, .up = up,
                    .age = inst->age, .uTail = uTail, .uHead = uHead,
                    .orbitRadius = fmaxf(emitR * 0.66f, 0.11f),
                    .width = Clamp(emitR * 0.075f, 0.018f, 0.068f),
                    .phaseOffset = (float)f * (2.0f * PI / (float)filCount),
                    .peelStrength = (cfg->spawnMode == VFX_LIQUID_SPAWN_STREAM) ? 0.50f : 0.88f
                };
                LiquidMesh_DrawTube(32, 8, GLMesh_EvalFilament, &fCtx,
                                    LIQUID_MESH_KIND_FOAMY_CREST, 0.48f, up, inst->age, flightFade * 0.86f);
            }
        }

        // ── Phase 3: Thuy-Anh Lagrangian ballistic impact sheets + vortex/drill ribbons ─
        if ((meshFlight || inst->impactSheetCount) && inst->age >= inst->impactTime) {
            float impAge = inst->age - inst->impactTime;
            float impDur = fmaxf(inst->totalDuration - inst->impactTime, 0.95f);
            float impFade = 1.0f - GL_SmoothStep(impDur * 0.64f, impDur, impAge);
            if (impFade > 0.01f) {
                float gy = GL_GroundY(cfg->target.x, cfg->target.z, cfg->target.y);
                Vector3 impCenter = {cfg->target.x, gy + 0.02f, cfg->target.z};
                float wetR = fmaxf(cfg->wetRadius, fmaxf(emitR * 2.2f, 1.15f));
                float spdScale = Clamp(cfg->splashVelocity / 4.2f, 0.65f, 2.0f);

                if (cfg->impactMode == VFX_LIQUID_IMPACT_VORTEX_MAELSTROM ||
                    cfg->impactMode == VFX_LIQUID_IMPACT_PIERCING_DRILL) {
                    bool isDrill = (cfg->impactMode == VFX_LIQUID_IMPACT_PIERCING_DRILL);
                    int vCount = isDrill ? 3 : 4;
                    for (int v = 0; v < vCount; ++v) {
                        GLMeshVortexCtx vCtx = {
                            .center = impCenter,
                            .groundY = gy,
                            .radius = isDrill ? fmaxf(emitR * 1.65f, 0.48f)
                                              : Lerp(emitR * 0.7f, wetR * 0.85f, GL_SmoothStep(0.0f, 0.55f, impAge)),
                            .height = (isDrill ? 1.85f : 1.45f) * (0.45f + 0.55f * sinf(Clamp(impAge / impDur, 0.0f, 1.0f) * PI)),
                            .age = impAge,
                            .fade = impFade,
                            .phase = (float)v * (2.0f * PI / (float)vCount),
                            .turns = isDrill ? 2.6f : 1.8f,
                            .tubeR = fmaxf(emitR * (isDrill ? 0.24f : 0.30f), 0.06f),
                            .drillMode = isDrill
                        };
                        LiquidMesh_DrawTube(32, 8, GLMesh_EvalImpactVortex, &vCtx,
                                            (v % 2 == 0) ? LIQUID_MESH_KIND_WATER_BODY : LIQUID_MESH_KIND_FOAMY_CREST,
                                            0.46f, (Vector3){0.0f, 1.0f, 0.0f}, inst->age, impFade);
                    }
                }

                /* Render Thuy-Anh Lagrangian ballistic sheets (Jacobian thickness + material rupture holes) */
                if (cfg->impactCrown || cfg->preset == VFX_LIQUID_PRESET_WHIP_LASH) {
                    for (int s = 0; s < inst->impactSheetCount; ++s) {
                        const LiquidMeshSheetDesc *sd = &inst->impactSheets[s];
                        if (impAge < sd->bornTime) continue;
                        int cols = (sd->mode == LIQUID_SHEET_REBOUND_JET) ? 48 : 84;
                        int rows = 11;
                        LiquidMesh_DrawLagrangianSheet(sd, impAge, cols, rows, impFade);
                    }
                }

                /* Keep subtle secondary accent ballistic tendrils only for explosive/deluge modes */
                if (cfg->impactMode == VFX_LIQUID_IMPACT_EXPLOSIVE_BURST ||
                    cfg->impactMode == VFX_LIQUID_IMPACT_DELUGE_CASCADE) {
                    bool isDeluge = (cfg->impactMode == VFX_LIQUID_IMPACT_DELUGE_CASCADE);
                    int jetN = 5;
                    float jetLife = impDur * 0.72f;
                    for (int j = 0; j < jetN; ++j) {
                        float h0 = AnalyticFlow_HaltonSeed(j + 17, 0);
                        float h1 = AnalyticFlow_HaltonSeed(j + 17, 1);
                        float ang = ((float)j / (float)jetN) * 2.0f * PI + (h0 - 0.5f) * 0.45f;
                        float vOut = (isDeluge ? 2.6f : 3.8f) * (0.75f + 0.45f * h1) * spdScale;
                        float vUp  = (isDeluge ? 4.4f : 5.1f) * (0.78f + 0.40f * h0) * spdScale;
                        Vector3 jOrig = {
                            impCenter.x + cosf(ang) * emitR * 0.30f,
                            impCenter.y + (isDeluge ? 1.2f * (1.0f - GL_SmoothStep(0.0f, 0.55f, impAge)) : 0.05f),
                            impCenter.z + sinf(ang) * emitR * 0.30f
                        };
                        Vector3 jVel = {
                            cosf(ang) * vOut + fwd.x * 0.55f,
                            isDeluge ? (-1.8f + vUp * 0.45f) : vUp,
                            sinf(ang) * vOut + fwd.z * 0.55f
                        };
                        float w0 = fmaxf(emitR * (0.16f + 0.08f * h1), 0.032f);
                        LiquidMesh_DrawBallisticJet(jOrig, jVel, 9.81f * fmaxf(cfg->gravityScale, 0.45f),
                                                    impAge, jetLife, w0, 0.85f,
                                                    14, 7,
                                                    (j % 2 == 0) ? LIQUID_MESH_KIND_WATER_BODY : LIQUID_MESH_KIND_FOAMY_CREST,
                                                    (float)j * 0.93f, inst->age, impFade * 0.85f);
                    }
                }
            }
        }

        LiquidMesh_End();
    }
}
