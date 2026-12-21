// Unified adapter: routes all MartialShockCone presets and handles through the
// single WebGL2-derived VFX_Shockwave pool and sheet renderer.

static VFX_MartialShockConeConfig s_liveShockConeCfg;
static bool s_liveShockConeInit = false;

static const char *const k_shockConePresetNames[VFX_SHOCKCONE_PRESET_COUNT] = {
    [VFX_SHOCKCONE_PRESSURE_FRONT] = "PRESSURE FRONT",
    [VFX_SHOCKCONE_HELICAL_WAKE]   = "HELICAL WAKE",
    [VFX_SHOCKCONE_GROUND_BREAKER] = "GROUND BREAKER",
    [VFX_SHOCKCONE_TWIN_PULSE]     = "TWIN PULSE",
    [VFX_SHOCKCONE_NEEDLE_FRONT]   = "NEEDLE FRONT",
    [VFX_SHOCKCONE_GLIDING]        = "GLIDING"
};

static const VFX_MartialShockConeConfig k_shockConePresets[VFX_SHOCKCONE_PRESET_COUNT] = {
    [VFX_SHOCKCONE_PRESSURE_FRONT] = {
        .preset = VFX_SHOCKCONE_PRESSURE_FRONT, .material = VC_MAT_METAL,
        .length = 2.65f, .maxRadius = 1.04f, .intensity = 1.0f, .swirl = 0.65f,
        .showRings = true, .showStreaks = true
    },
    [VFX_SHOCKCONE_HELICAL_WAKE] = {
        .preset = VFX_SHOCKCONE_HELICAL_WAKE, .material = VC_MAT_WOOD,
        .length = 3.0f, .maxRadius = 1.02f, .intensity = 1.10f, .swirl = 1.60f
    },
    [VFX_SHOCKCONE_GROUND_BREAKER] = {
        .preset = VFX_SHOCKCONE_GROUND_BREAKER, .material = VC_MAT_EARTH,
        .length = 2.35f, .maxRadius = 1.66f, .intensity = 1.24f
    },
    [VFX_SHOCKCONE_TWIN_PULSE] = {
        .preset = VFX_SHOCKCONE_TWIN_PULSE, .material = VC_MAT_WATER,
        .length = 2.80f, .maxRadius = 1.16f, .intensity = 1.23f, .swirl = 0.13f,
        .showRings = true
    },
    [VFX_SHOCKCONE_NEEDLE_FRONT] = {
        .preset = VFX_SHOCKCONE_NEEDLE_FRONT, .material = VC_MAT_FIRE,
        .length = 3.20f, .maxRadius = 0.58f, .intensity = 1.18f, .swirl = 0.24f,
        .showStreaks = true
    },
    [VFX_SHOCKCONE_GLIDING] = {
        .preset = VFX_SHOCKCONE_GLIDING, .material = VC_MAT_METAL,
        .length = 3.10f, .maxRadius = 0.72f, .intensity = 1.15f, .swirl = 0.35f,
        .showStreaks = true, .cruise = true
    }
};

static const char *const k_shockConeMatNames[VC_MAT_COUNT] = {
    [VC_MAT_FIRE] = "FIRE", [VC_MAT_ICE] = "ICE", [VC_MAT_WATER] = "WATER",
    [VC_MAT_LIGHTNING] = "LIGHTNING", [VC_MAT_EARTH] = "EARTH", [VC_MAT_WOOD] = "WOOD",
    [VC_MAT_METAL] = "METAL", [VC_MAT_TAIJI] = "TAIJI", [VC_MAT_HOLY] = "HOLY",
    [VC_MAT_VOID] = "VOID", [VC_MAT_POISON] = "POISON", [VC_MAT_QI] = "QI"
};

static VFX_MartialShockConePreset MSC_ValidPreset(VFX_MartialShockConePreset preset)
{
    return (unsigned int)preset < VFX_SHOCKCONE_PRESET_COUNT ? preset : VFX_SHOCKCONE_PRESSURE_FRONT;
}

const char *VFX_MartialShockConePreset_Name(VFX_MartialShockConePreset preset)
{
    return k_shockConePresetNames[MSC_ValidPreset(preset)];
}

VFX_MartialShockConeConfig VFX_MartialShockCone_DefaultConfig(void)
{
    return k_shockConePresets[VFX_SHOCKCONE_PRESSURE_FRONT];
}

void VFX_MartialShockCone_ApplyPreset(VFX_MartialShockConeConfig *cfg, VFX_MartialShockConePreset preset)
{
    if (cfg) *cfg = k_shockConePresets[MSC_ValidPreset(preset)];
}

VFX_MartialShockConeConfig *VFX_MartialShockCone_GetLiveConfig(void)
{
    if (!s_liveShockConeInit) {
        s_liveShockConeCfg = VFX_MartialShockCone_DefaultConfig();
        s_liveShockConeInit = true;
    }
    return &s_liveShockConeCfg;
}

int VFX_MartialShockCone_GetParams(VFX_MartialShockConeConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Preset", .group = "Shock Cone", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->preset, .minInt = 0, .maxInt = (int)VFX_SHOCKCONE_PRESET_COUNT - 1,
            .enumNames = k_shockConePresetNames, .enumCount = (int)VFX_SHOCKCONE_PRESET_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Element", .group = "Shock Cone", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->material, .minInt = 0, .maxInt = VC_MAT_COUNT - 1,
            .enumNames = k_shockConeMatNames, .enumCount = VC_MAT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Length", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->length, .minFloat = 0.8f, .maxFloat = 5.0f, .stepFloat = 0.15f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Max Radius", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->maxRadius, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Intensity", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->intensity, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams && cfg->preset != VFX_SHOCKCONE_GROUND_BREAKER) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->swirl, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams && (cfg->preset == VFX_SHOCKCONE_PRESSURE_FRONT ||
                          cfg->preset == VFX_SHOCKCONE_HELICAL_WAKE ||
                          cfg->preset == VFX_SHOCKCONE_TWIN_PULSE)) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Secondary Collar", .group = "Layers", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->showRings
        };
    }
    if (n < maxParams && (cfg->preset == VFX_SHOCKCONE_PRESSURE_FRONT ||
                          cfg->preset == VFX_SHOCKCONE_NEEDLE_FRONT)) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Velocity Streaks", .group = "Layers", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->showStreaks
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Cruise (hold + flow)", .group = "Mode", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->cruise
        };
    }
    return n;
}

static VFX_ShockwaveVariant MSC_StyleForMaterial(VC_MaterialId mat, VFX_MartialShockConePreset preset)
{
    if (preset == VFX_SHOCKCONE_GROUND_BREAKER) return VFX_SHOCKWAVE_SOLAR_INFERNO;
    if (preset == VFX_SHOCKCONE_HELICAL_WAKE)   return VFX_SHOCKWAVE_EIGHT_WINDS;
    switch (mat) {
        case VC_MAT_FIRE:      return VFX_SHOCKWAVE_SOLAR_INFERNO;
        case VC_MAT_LIGHTNING: return VFX_SHOCKWAVE_THUNDER;
        case VC_MAT_WOOD:
        case VC_MAT_TAIJI:     return VFX_SHOCKWAVE_EIGHT_WINDS;
        case VC_MAT_ICE:       return VFX_SHOCKWAVE_FROST;
        case VC_MAT_EARTH:
        case VC_MAT_HOLY:      return VFX_SHOCKWAVE_GOLD;
        default:               return VFX_SHOCKWAVE_SWORD_QI;
    }
}

static float MSC_ToShockwaveDesc(Vector3 dir, const VFX_MartialShockConeConfig *cfg,
                                 unsigned int seed, VFX_ShockwaveDesc *out)
{
    const VFX_MartialShockConeConfig *c = cfg ? cfg : &k_shockConePresets[VFX_SHOCKCONE_PRESSURE_FRONT];
    VFX_MartialShockConePreset preset = MSC_ValidPreset(c->preset);
    float length = (isfinite(c->length) && c->length >= 0.2f) ? c->length : 2.2f;
    float maxRadius = (isfinite(c->maxRadius) && c->maxRadius >= 0.1f) ? c->maxRadius : 0.85f;
    Vector3 d = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){0.0f, 0.0f, 1.0f};

    *out = VFX_Shockwave_DefaultDesc(MSC_StyleForMaterial(c->material, preset));
    out->arcForward = d;
    out->intensity = (isfinite(c->intensity) && c->intensity >= 0.05f) ? Clamp(c->intensity, 0.05f, 2.2f) : 1.0f;
    out->seed = seed;
    out->cruise = c->cruise;
    out->swirl = 0.70f + Clamp(c->swirl, 0.0f, 2.5f) * 0.72f;

    if (preset == VFX_SHOCKCONE_GROUND_BREAKER) {
        out->shape = VFX_SHOCKWAVE_SHAPE_CRESCENT;
        out->arcSpan = 2.65f;
        out->width = 0.56f;
        out->height = 0.24f;
        return fmaxf(length * 0.82f, maxRadius * 1.35f);
    }

    float waveRadius = maxRadius / 0.79f;
    out->shape = VFX_SHOCKWAVE_SHAPE_CONE;
    out->height = Clamp(length / fmaxf(waveRadius, 0.05f), 0.35f, 6.0f);
    out->tip = 0.14f;
    out->showCollar = c->showRings;

    switch (preset) {
        case VFX_SHOCKCONE_HELICAL_WAKE:
            out->tip = 0.18f;
            out->swirl = 0.85f + Clamp(c->swirl, 0.0f, 2.5f) * 1.15f;
            break;
        case VFX_SHOCKCONE_TWIN_PULSE:
            out->tip = 0.34f;
            out->showCollar = false;
            out->twinPulse = c->showRings;
            break;
        case VFX_SHOCKCONE_NEEDLE_FRONT:
            out->tip = 0.04f;
            break;
        case VFX_SHOCKCONE_GLIDING:
            out->tip = 0.06f;
            out->cruise = true;
            break;
        default:
            break;
    }
    return waveRadius;
}

void VFX_ComposeMartialShockConeEx(Vector3 origin, Vector3 dir, float t01,
                                   const VFX_MartialShockConeConfig *cfg, unsigned int seed)
{
    VFX_ShockwaveDesc desc;
    float radius = MSC_ToShockwaveDesc(dir, cfg, seed, &desc);
    VC_MaterialId mat = cfg ? cfg->material : VC_MAT_METAL;
    VFX_ComposeShockwaveEx(origin, (Vector3){0.0f, 1.0f, 0.0f}, mat, radius, t01, &desc);
}

void VFX_ComposeMartialShockCone(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                                 float length, float maxRadius, float t01)
{
    VFX_MartialShockConeConfig cfg = VFX_MartialShockCone_DefaultConfig();
    cfg.material = mat;
    cfg.length = length;
    cfg.maxRadius = maxRadius;
    unsigned int seed = (unsigned int)(fabsf(origin.x * 131.0f + origin.y * 53.0f + origin.z * 257.0f)) + 17u;
    VFX_ComposeMartialShockConeEx(origin, dir, t01, &cfg, seed);
}

int VFX_MartialShockCone_SpawnEx(Vector3 origin, Vector3 dir,
                                 const VFX_MartialShockConeConfig *cfg, float duration)
{
    VFX_ShockwaveDesc desc;
    float radius = MSC_ToShockwaveDesc(dir, cfg, 0u, &desc);
    VC_MaterialId mat = cfg ? cfg->material : VC_MAT_METAL;
    float dur = (isfinite(duration) && duration > 0.06f) ? duration : 0.28f;
    float length = (cfg && cfg->length >= 0.2f) ? cfg->length : 2.2f;
    float maxRadius = (cfg && cfg->maxRadius >= 0.1f) ? cfg->maxRadius : 0.85f;
    int handle = VFX_SpawnShockwaveEx(origin, (Vector3){0.0f, 1.0f, 0.0f}, mat, radius, dur, &desc);
    if (handle > 0) {
        ScreenDistort_Add(Vector3Add(origin, Vector3Scale(desc.arcForward, length * 0.45f)),
                          maxRadius * 1.45f, 0.038f, dur * 0.82f, 1.9f);
    }
    return handle;
}

int VFX_MartialShockCone_Spawn(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                               float length, float maxRadius, float duration)
{
    VFX_MartialShockConeConfig cfg = VFX_MartialShockCone_DefaultConfig();
    cfg.material  = mat;
    cfg.length    = (length > 0.2f) ? length : 2.2f;
    cfg.maxRadius = (maxRadius > 0.1f) ? maxRadius : 0.85f;
    return VFX_MartialShockCone_SpawnEx(origin, dir, &cfg, duration);
}

int VFX_MartialShockCone_SpawnCruise(Vector3 origin, Vector3 dir,
                                     const VFX_MartialShockConeConfig *cfg, float duration)
{
    VFX_MartialShockConeConfig c = cfg ? *cfg : VFX_MartialShockCone_DefaultConfig();
    c.cruise = true;
    return VFX_MartialShockCone_SpawnEx(origin, dir, &c, duration);
}

void VFX_MartialShockCone_SetTransform(int handle, Vector3 origin, Vector3 dir)
{
    Shockwave_SetPoolTransform(handle, origin, dir);
}

void VFX_MartialShockCone_Stop(int handle)
{
    Shockwave_StopPool(handle);
}

// Pool update and draw are now owned solely by Shockwave_Update/Shockwave_DrawPool.
static void VC_MartialShockCone_Update(float dt) { (void)dt; }
static void VC_MartialShockCone_Draw3D(Camera3D cam) { (void)cam; }
