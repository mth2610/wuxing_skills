// ── vc_sword_fan.inl ─────────────────────────────────────────────────────────
// Primary VFX: Pleated Radial Sword-Qi Fan & Leading Crescent Rim (Kiếm Phiến)
// Inspired by Độc Cô Cửu Kiếm: Tổng Quyết Thức (wr8MJJUyttA 00:32.25–00:35.75):
//   - Curved 3D polar fan strip (innerRadius -> outerRadius, arcDeg sweep, cup)
//   - Pure analytical shader (0 samplers -> zero multi-sampler hazard under rlvk)
//   - Deep ink carrier + fwidth-AA pleated blade ribs + blazing leading rim
//   - Zero malloc/free; static pool of 24 instances.
// ─────────────────────────────────────────────────────────────────────────────

#define VC_SWORD_FAN_MAX 24

typedef struct {
    Vector3 body;
    Vector3 mid;
    Vector3 rim;
} SF_Palette;

static const SF_Palette k_sfPalettes[VFX_SWORD_FAN_PRESET_COUNT] = {
    [VFX_SWORD_FAN_AZURE_INK] = {
        {0.030f, 0.085f, 0.240f}, // Deep midnight-indigo ink body
        {0.160f, 0.540f, 1.000f}, // Electric cobalt-azure ribs
        {0.820f, 0.960f, 1.000f}  // Blazing ice-white crescent rim
    },
    [VFX_SWORD_FAN_SILVER_MACH] = {
        {0.100f, 0.120f, 0.155f}, // Tempered gunmetal ink body
        {0.620f, 0.720f, 0.840f}, // Cold forged steel ribs
        {0.970f, 0.990f, 1.000f}  // Pure white mach rim
    },
    [VFX_SWORD_FAN_SOLAR_BLADE] = {
        {0.180f, 0.045f, 0.025f}, // Charred crimson-soot body
        {1.000f, 0.420f, 0.080f}, // Molten amber-orange ribs
        {1.000f, 0.920f, 0.550f}  // Hot solar-gold crescent rim
    }
};

static const char *const k_sfPresetNames[VFX_SWORD_FAN_PRESET_COUNT] = {
    "AZURE INK (DOC CO)",
    "SILVER MACH (KIM)",
    "SOLAR BLADE (HOA)"
};

typedef struct {
    Shader shader;
    int phase, style, body, mid, rim;
} SF_Shader;

static SF_Shader s_sfShader = {0};
static bool      s_sfShaderTried = false;

static VFX_SwordFanConfig s_sfLiveCfg;
static bool s_sfLiveInit = false;

typedef struct {
    bool active;
    int id;
    Vector3 center;
    Vector3 dir;
    Vector3 normal;
    VFX_SwordFanConfig cfg;
    float elapsed, duration;
} SF_Slot;

static SF_Slot s_sfPool[VC_SWORD_FAN_MAX];
static int     s_sfNextId = 1;

static void SF_InitShader(void)
{
    if (s_sfShaderTried) return;
    s_sfShaderTried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/sword_fan.vs",
                                           "core/shaders/sword_fan.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return;
    s_sfShader = (SF_Shader){
        .shader = sh,
        .phase  = GetShaderLocation(sh, "u_phase"),
        .style  = GetShaderLocation(sh, "u_style"),
        .body   = GetShaderLocation(sh, "u_body"),
        .mid    = GetShaderLocation(sh, "u_mid"),
        .rim    = GetShaderLocation(sh, "u_rim")
    };
}

static VFX_SwordFanPreset SF_ValidPreset(VFX_SwordFanPreset p)
{
    return (unsigned int)p < VFX_SWORD_FAN_PRESET_COUNT ? p : VFX_SWORD_FAN_AZURE_INK;
}

const char *VFX_SwordFanPreset_Name(VFX_SwordFanPreset preset)
{
    return k_sfPresetNames[SF_ValidPreset(preset)];
}

VFX_SwordFanConfig VFX_SwordFan_DefaultConfig(VFX_SwordFanPreset preset)
{
    return (VFX_SwordFanConfig){
        .preset      = SF_ValidPreset(preset),
        .innerRadius = 0.55f,
        .outerRadius = 3.25f,
        .arcDeg      = 108.0f,
        .cupHeight   = 0.22f,
        .ribCount    = 18,
        .duration    = 0.65f,
        .intensity   = 1.15f,
        .bloomBoost  = 1.25f,
        .inkDensity  = 0.88f,
        .reverseSweep = false,
        .seed        = 0.0f
    };
}

void VFX_SwordFan_ApplyPreset(VFX_SwordFanConfig *cfg, VFX_SwordFanPreset preset)
{
    if (!cfg) return;
    VFX_SwordFanPreset p = SF_ValidPreset(preset);
    cfg->preset = p;
}

VFX_SwordFanConfig *VFX_SwordFan_GetLiveConfig(void)
{
    if (!s_sfLiveInit) {
        s_sfLiveCfg = VFX_SwordFan_DefaultConfig(VFX_SWORD_FAN_AZURE_INK);
        s_sfLiveInit = true;
    }
    return &s_sfLiveCfg;
}

int VFX_SwordFan_GetParams(VFX_SwordFanConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Sword Fan", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->preset, .enumNames = k_sfPresetNames,
        .enumCount = VFX_SWORD_FAN_PRESET_COUNT,
        .minInt = 0, .maxInt = VFX_SWORD_FAN_PRESET_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Outer R", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->outerRadius, .minFloat = 0.8f, .maxFloat = 8.0f, .stepFloat = 0.15f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Arc Deg", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->arcDeg, .minFloat = 25.0f, .maxFloat = 200.0f, .stepFloat = 5.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Ribs", .group = "Shape", .type = VFX_PARAM_INT,
        .valPtr = &cfg->ribCount, .minInt = 6, .maxInt = 32
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Cup Height", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->cupHeight, .minFloat = -0.8f, .maxFloat = 1.2f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->intensity, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Ink Density", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->inkDensity, .minFloat = 0.1f, .maxFloat = 1.6f, .stepFloat = 0.05f
    };
    return n;
}

void VFX_ComposeSwordFanEx(Vector3 center, Vector3 forward, Vector3 normal,
                           float t01, const VFX_SwordFanConfig *cfgIn)
{
    if (!(t01 > 0.0f && t01 < 1.0f)) return;
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return;

    SF_InitShader();
    if (s_sfShader.shader.id == 0) return;

    VFX_SwordFanConfig cfg = cfgIn ? *cfgIn : VFX_SwordFan_DefaultConfig(VFX_SWORD_FAN_AZURE_INK);
    VFX_SwordFanPreset preset = SF_ValidPreset(cfg.preset);
    const SF_Palette *pal = &k_sfPalettes[preset];

    Vector3 nrm = Vector3LengthSqr(normal) > 1e-4f ? Vector3Normalize(normal) : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 fwd = Vector3Subtract(forward, Vector3Scale(nrm, Vector3DotProduct(forward, nrm)));
    if (Vector3LengthSqr(fwd) < 1e-4f) {
        Vector3 ref = fabsf(nrm.y) < 0.9f ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){0.0f, 0.0f, 1.0f};
        fwd = Vector3CrossProduct(ref, nrm);
    }
    fwd = Vector3Normalize(fwd);
    Vector3 right = Vector3Normalize(Vector3CrossProduct(nrm, fwd));

    float rIn = fmaxf(0.05f, isfinite(cfg.innerRadius) ? cfg.innerRadius : 0.55f);
    float rOut = fmaxf(rIn + 0.25f, isfinite(cfg.outerRadius) ? cfg.outerRadius : 3.25f);
    float arcRad = Clamp(isfinite(cfg.arcDeg) ? cfg.arcDeg : 108.0f, 15.0f, 355.0f) * (PI / 180.0f);
    float cup = isfinite(cfg.cupHeight) ? cfg.cupHeight : 0.22f;
    float ribs = (float)Clamp(cfg.ribCount > 0 ? cfg.ribCount : 18, 4, 40);
    float intensity = Clamp(isfinite(cfg.intensity) ? cfg.intensity : 1.15f, 0.05f, 3.0f);
    float bloom = Clamp(isfinite(cfg.bloomBoost) ? cfg.bloomBoost : 1.25f, 0.1f, 3.0f);
    float ink = Clamp(isfinite(cfg.inkDensity) ? cfg.inkDensity : 0.88f, 0.0f, 2.0f);
    float seed = isfinite(cfg.seed) && cfg.seed != 0.0f ? cfg.seed : (center.x * 0.37f + center.z * 0.71f);

    float phaseV[4] = {Clamp(t01, 0.001f, 0.999f), ribs, intensity, seed};
    float styleV[4] = {bloom, ink, cfg.reverseSweep ? -1.0f : 1.0f, 0.0f};

    int segU = (int)Clamp(arcRad * 28.0f, 24.0f, 64.0f);
    const float halfArc = arcRad * 0.5f;

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDisableBackfaceCulling();
    SkillManager_BeginShader(s_sfShader.shader);
    if (s_sfShader.phase >= 0) SetShaderValue(s_sfShader.shader, s_sfShader.phase, phaseV, SHADER_UNIFORM_VEC4);
    if (s_sfShader.style >= 0) SetShaderValue(s_sfShader.shader, s_sfShader.style, styleV, SHADER_UNIFORM_VEC4);
    if (s_sfShader.body >= 0)  SetShaderValue(s_sfShader.shader, s_sfShader.body,  &pal->body, SHADER_UNIFORM_VEC3);
    if (s_sfShader.mid >= 0)   SetShaderValue(s_sfShader.shader, s_sfShader.mid,   &pal->mid, SHADER_UNIFORM_VEC3);
    if (s_sfShader.rim >= 0)   SetShaderValue(s_sfShader.shader, s_sfShader.rim,   &pal->rim, SHADER_UNIFORM_VEC3);

    rlSetTexture(0);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    rlNormal3f(0.0f, 1.0f, 0.0f);
    for (int i = 0; i < segU; ++i) {
        rlCheckRenderBatchLimit(4);
        float u0 = (float)i / (float)segU;
        float u1 = (float)(i + 1) / (float)segU;
        float a0 = (u0 - 0.5f) * arcRad;
        float a1 = (u1 - 0.5f) * arcRad;
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);
        float bow0 = 1.0f - (a0 / fmaxf(halfArc, 0.01f)) * (a0 / fmaxf(halfArc, 0.01f));
        float bow1 = 1.0f - (a1 / fmaxf(halfArc, 0.01f)) * (a1 / fmaxf(halfArc, 0.01f));

        Vector3 dir0 = Vector3Add(Vector3Scale(fwd, c0), Vector3Scale(right, s0));
        Vector3 dir1 = Vector3Add(Vector3Scale(fwd, c1), Vector3Scale(right, s1));
        Vector3 lift0 = Vector3Scale(nrm, cup * bow0);
        Vector3 lift1 = Vector3Scale(nrm, cup * bow1);

        Vector3 p0i = Vector3Add(center, Vector3Scale(dir0, rIn));
        Vector3 p1i = Vector3Add(center, Vector3Scale(dir1, rIn));
        Vector3 p1o = Vector3Add(Vector3Add(center, Vector3Scale(dir1, rOut)), lift1);
        Vector3 p0o = Vector3Add(Vector3Add(center, Vector3Scale(dir0, rOut)), lift0);

        rlTexCoord2f(u0, 0.0f); rlVertex3f(p0i.x, p0i.y, p0i.z);
        rlTexCoord2f(u1, 0.0f); rlVertex3f(p1i.x, p1i.y, p1i.z);
        rlTexCoord2f(u1, 1.0f); rlVertex3f(p1o.x, p1o.y, p1o.z);
        rlTexCoord2f(u0, 1.0f); rlVertex3f(p0o.x, p0o.y, p0o.z);
    }
    rlEnd();
    rlDrawRenderBatchActive();
    SkillManager_EndShader();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

void VFX_ComposeSwordFan(Vector3 center, Vector3 forward, VFX_SwordFanPreset preset,
                         float outerRadius, float arcDeg, float t01)
{
    VFX_SwordFanConfig cfg = VFX_SwordFan_DefaultConfig(preset);
    cfg.outerRadius = outerRadius;
    cfg.arcDeg = arcDeg;
    VFX_ComposeSwordFanEx(center, forward, (Vector3){0.0f, 1.0f, 0.0f}, t01, &cfg);
}

int VFX_SwordFan_SpawnEx(Vector3 center, Vector3 forward, Vector3 normal,
                         const VFX_SwordFanConfig *cfgIn)
{
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return 0;
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < VC_SWORD_FAN_MAX; ++i) {
        if (!s_sfPool[i].active) { slot = i; break; }
        float p = s_sfPool[i].duration > 0.0f ? s_sfPool[i].elapsed / s_sfPool[i].duration : 1.0f;
        if (p > oldest) { oldest = p; slot = i; }
    }
    VFX_SwordFanConfig cfg = cfgIn ? *cfgIn : VFX_SwordFan_DefaultConfig(VFX_SWORD_FAN_AZURE_INK);
    float dur = (isfinite(cfg.duration) && cfg.duration > 0.05f) ? cfg.duration : 0.65f;
    int id = s_sfNextId++;
    if (s_sfNextId <= 0) s_sfNextId = 1;
    s_sfPool[slot] = (SF_Slot){
        .active = true, .id = id, .center = center, .dir = forward, .normal = normal,
        .cfg = cfg, .elapsed = 0.0f, .duration = dur
    };
    return id;
}

int VFX_SwordFan_Spawn(Vector3 center, Vector3 forward, VFX_SwordFanPreset preset,
                       float outerRadius, float arcDeg, float duration)
{
    VFX_SwordFanConfig cfg = VFX_SwordFan_DefaultConfig(preset);
    cfg.outerRadius = outerRadius;
    cfg.arcDeg = arcDeg;
    cfg.duration = duration;
    return VFX_SwordFan_SpawnEx(center, forward, (Vector3){0.0f, 1.0f, 0.0f}, &cfg);
}

void VFX_SwordFan_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_SWORD_FAN_MAX; ++i) {
        if (s_sfPool[i].active && s_sfPool[i].id == handle) {
            s_sfPool[i].active = false;
            return;
        }
    }
}

static void VC_SwordFan_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < VC_SWORD_FAN_MAX; ++i) {
        if (!s_sfPool[i].active) continue;
        s_sfPool[i].elapsed += dt;
        if (s_sfPool[i].elapsed >= s_sfPool[i].duration) s_sfPool[i].active = false;
    }
}

static void VC_SwordFan_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < VC_SWORD_FAN_MAX; ++i) {
        const SF_Slot *s = &s_sfPool[i];
        if (!s->active) continue;
        float t01 = Clamp(s->elapsed / s->duration, 0.001f, 0.999f);
        VFX_ComposeSwordFanEx(s->center, s->dir, s->normal, t01, &s->cfg);
    }
}
