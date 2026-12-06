// ── Common Primary: Descending Sky Strike Beam ──────────────────────────────
// Decomposed from "Nong Mac Hoan The" Layer 8A (beamMaterial).
// Crossed vertical planes erupting top-to-bottom via strikeHead descent reveal,
// internal jagged lightning filament, luminous shaft core, and ground flare.
// Dual-pass BODY + EMISSION for full daylight/snow contrast.

#define SB_MAX_INST      10
#define SB_MAX_PLANES    5

typedef struct {
    bool active;
    Vector3 groundPos;
    VFX_StrikeBeamConfig cfg;
    float elapsed;
    float duration;
} VC_StrikeBeamInst;

typedef struct {
    Vector3 shadowColor;
    Vector3 bodyColor;
    Vector3 coreColor;
    Color lightColor;
    float emissionGain;
    float boltJitter;
} VC_StrikeBeamStyle;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int coreColorLoc;
    int motionLoc;
    int renderLoc;
    bool attempted;
    bool loaded;
} VC_StrikeBeamShader;

static VC_StrikeBeamInst s_strikeBeams[SB_MAX_INST] = {0};
static VC_StrikeBeamShader s_strikeBeamShader = {0};
static VFX_StrikeBeamConfig s_liveStrikeBeamCfg;
static bool s_liveStrikeBeamInit = false;

static const char *const k_strikeBeamNames[VFX_STRIKE_BEAM_VARIANT_COUNT] = {
    "TAIJI SKY STRIKE",
    "AZURE THUNDER",
    "SOLAR TRIBULATION",
    "CRIMSON SMITE"
};

static const VC_StrikeBeamStyle k_strikeBeamStyles[VFX_STRIKE_BEAM_VARIANT_COUNT] = {
    // TAIJI_WHITE: dark slate storm sheath (reads clearly on bright snow) + crisp white-jade lightning core
    { { 0.04f, 0.05f, 0.09f }, { 0.22f, 0.27f, 0.36f }, { 0.96f, 0.99f, 1.00f }, { 225, 240, 255, 255 }, 2.75f, 1.15f },
    // AZURE_THUNDER: deep midnight indigo + vivid electric cyan filament
    { { 0.04f, 0.10f, 0.24f }, { 0.18f, 0.56f, 0.92f }, { 0.72f, 0.96f, 1.00f }, { 120, 220, 255, 255 }, 3.35f, 1.25f },
    // SOLAR_GOLD: charred bronze sheath + blazing solar amber bolt
    { { 0.18f, 0.08f, 0.02f }, { 0.86f, 0.54f, 0.12f }, { 1.00f, 0.94f, 0.64f }, { 255, 215, 110, 255 }, 3.20f, 0.90f },
    // CRIMSON_TRIBULATION: dark cinder sheath + blood-vermilion plasma bolt
    { { 0.14f, 0.02f, 0.03f }, { 0.80f, 0.14f, 0.12f }, { 1.00f, 0.78f, 0.66f }, { 255, 110, 90, 255 },  3.15f, 1.15f },
};

const char *VFX_StrikeBeamVariant_Name(VFX_StrikeBeamVariant v)
{
    if ((int)v < 0 || v >= VFX_STRIKE_BEAM_VARIANT_COUNT) return k_strikeBeamNames[0];
    return k_strikeBeamNames[v];
}

VFX_StrikeBeamConfig VFX_StrikeBeam_DefaultConfig(void)
{
    VFX_StrikeBeamConfig cfg = {
        .variant = VFX_STRIKE_BEAM_TAIJI_WHITE,
        .height = 15.0f,
        .width = 3.4f,
        .planeCount = 2,
        .intensity = 1.0f,
        .boltJitter = 1.0f,
        .seed = 4.19f
    };
    return cfg;
}

VFX_StrikeBeamConfig *VFX_StrikeBeam_GetLiveConfig(void)
{
    if (!s_liveStrikeBeamInit) {
        s_liveStrikeBeamCfg = VFX_StrikeBeam_DefaultConfig();
        s_liveStrikeBeamInit = true;
    }
    return &s_liveStrikeBeamCfg;
}

int VFX_StrikeBeam_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_StrikeBeamConfig *c = (VFX_StrikeBeamConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Strike Beam", .type = VFX_PARAM_ENUM,
            .valPtr = &c->variant, .minInt = 0, .maxInt = VFX_STRIKE_BEAM_VARIANT_COUNT - 1,
            .enumNames = k_strikeBeamNames, .enumCount = VFX_STRIKE_BEAM_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Height", .group = "Strike Beam", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->height, .minFloat = 2.0f, .maxFloat = 24.0f, .stepFloat = 0.5f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Width", .group = "Strike Beam", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->width, .minFloat = 0.4f, .maxFloat = 6.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Planes", .group = "Strike Beam", .type = VFX_PARAM_INT,
            .valPtr = &c->planeCount, .minInt = 2, .maxInt = SB_MAX_PLANES
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Intensity", .group = "Strike Beam", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->intensity, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Bolt Jitter", .group = "Strike Beam", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->boltJitter, .minFloat = 0.0f, .maxFloat = 2.2f, .stepFloat = 0.1f
        };
    }
    return n;
}

static bool StrikeBeam_EnsureShader(void)
{
    if (!s_strikeBeamShader.attempted) {
        s_strikeBeamShader.attempted = true;
        s_strikeBeamShader.shader = ResourceManager_LoadShader(
            "core/shaders/strike_beam.vs",
            "core/shaders/strike_beam.fs");
        if (s_strikeBeamShader.shader.id > 0) {
            s_strikeBeamShader.shadowColorLoc = GetShaderLocation(s_strikeBeamShader.shader, "u_shadowColor");
            s_strikeBeamShader.bodyColorLoc   = GetShaderLocation(s_strikeBeamShader.shader, "u_bodyColor");
            s_strikeBeamShader.coreColorLoc   = GetShaderLocation(s_strikeBeamShader.shader, "u_coreColor");
            s_strikeBeamShader.motionLoc      = GetShaderLocation(s_strikeBeamShader.shader, "u_motion");
            s_strikeBeamShader.renderLoc      = GetShaderLocation(s_strikeBeamShader.shader, "u_render");
            s_strikeBeamShader.loaded = true;
        }
    }
    return s_strikeBeamShader.loaded;
}

void VFX_ComposeStrikeBeamEx(Vector3 groundPos, float t01, const VFX_StrikeBeamConfig *cfgPtr)
{
    VFX_StrikeBeamConfig cfg = cfgPtr ? *cfgPtr : VFX_StrikeBeam_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if ((int)cfg.variant < 0 || cfg.variant >= VFX_STRIKE_BEAM_VARIANT_COUNT)
        cfg.variant = VFX_STRIKE_BEAM_TAIJI_WHITE;
    if (cfg.planeCount < 2) cfg.planeCount = 2;
    if (cfg.planeCount > SB_MAX_PLANES) cfg.planeCount = SB_MAX_PLANES;
    if (cfg.height < 0.8f) cfg.height = 0.8f;
    if (cfg.width < 0.2f) cfg.width = 0.2f;

    VC_StrikeBeamStyle st = k_strikeBeamStyles[cfg.variant];
    // HTML beamParams.x = min(1.0, p * 14.0): descends top-to-bottom quickly on impact
    float strikeHead = fminf(1.0f, t01 * 14.0f);
    float ageSec = t01 * 1.4f;
    float halfW = cfg.width * 0.5f;
    bool hasShader = StrikeBeam_EnsureShader();

    for (int pass = 0; pass < 2; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_strikeBeamShader.shader);
            float shadow[3] = { st.shadowColor.x, st.shadowColor.y, st.shadowColor.z };
            float body[3]   = { st.bodyColor.x,   st.bodyColor.y,   st.bodyColor.z };
            float core[3]   = { st.coreColor.x,   st.coreColor.y,   st.coreColor.z };
            float motion[4] = { t01, ageSec, strikeHead, cfg.seed };
            float render[4] = { cfg.intensity, st.emissionGain * cfg.intensity, (pass == 0) ? 0.0f : 1.0f, st.boltJitter * cfg.boltJitter };
            if (s_strikeBeamShader.shadowColorLoc >= 0) SetShaderValue(s_strikeBeamShader.shader, s_strikeBeamShader.shadowColorLoc, shadow, SHADER_UNIFORM_VEC3);
            if (s_strikeBeamShader.bodyColorLoc >= 0)   SetShaderValue(s_strikeBeamShader.shader, s_strikeBeamShader.bodyColorLoc, body, SHADER_UNIFORM_VEC3);
            if (s_strikeBeamShader.coreColorLoc >= 0)   SetShaderValue(s_strikeBeamShader.shader, s_strikeBeamShader.coreColorLoc, core, SHADER_UNIFORM_VEC3);
            if (s_strikeBeamShader.motionLoc >= 0)      SetShaderValue(s_strikeBeamShader.shader, s_strikeBeamShader.motionLoc, motion, SHADER_UNIFORM_VEC4);
            if (s_strikeBeamShader.renderLoc >= 0)      SetShaderValue(s_strikeBeamShader.shader, s_strikeBeamShader.renderLoc, render, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        for (int p = 0; p < cfg.planeCount; p++) {
            float yaw = ((float)p / (float)cfg.planeCount) * PI + 0.35f;
            float dx = cosf(yaw) * halfW;
            float dz = sinf(yaw) * halfW;
            Vector3 nx = { -sinf(yaw), 0.0f, cosf(yaw) };
            rlNormal3f(nx.x, nx.y, nx.z);

            // Subdivide base horizontally across 4 segments so ground-flare bottom hugs sloped terrain
            const int H_SEGS = 4;
            for (int hs = 0; hs < H_SEGS; hs++) {
                float u0 = (float)hs / (float)H_SEGS;
                float u1 = (float)(hs + 1) / (float)H_SEGS;
                float s0 = u0 * 2.0f - 1.0f;
                float s1 = u1 * 2.0f - 1.0f;

                float x0 = groundPos.x + dx * s0, z0 = groundPos.z + dz * s0;
                float x1 = groundPos.x + dx * s1, z1 = groundPos.z + dz * s1;
                float g0 = VFX_GroundHeightFromMap(x0, z0, NULL);
                float g1 = VFX_GroundHeightFromMap(x1, z1, NULL);
                float y0 = (g0 > -1000.0f && g0 > groundPos.y - 2.0f) ? (g0 - 0.03f) : (groundPos.y - 0.03f);
                float y1 = (g1 > -1000.0f && g1 > groundPos.y - 2.0f) ? (g1 - 0.03f) : (groundPos.y - 0.03f);

                Vector3 b0 = { x0, y0, z0 };
                Vector3 b1 = { x1, y1, z1 };
                Vector3 t0 = { x0, groundPos.y + cfg.height, z0 };
                Vector3 t1 = { x1, groundPos.y + cfg.height, z1 };

                rlTexCoord2f(u0, 0.0f); rlVertex3f(b0.x, b0.y, b0.z);
                rlTexCoord2f(u1, 0.0f); rlVertex3f(b1.x, b1.y, b1.z);
                rlTexCoord2f(u1, 1.0f); rlVertex3f(t1.x, t1.y, t1.z);

                rlTexCoord2f(u0, 0.0f); rlVertex3f(b0.x, b0.y, b0.z);
                rlTexCoord2f(u1, 1.0f); rlVertex3f(t1.x, t1.y, t1.z);
                rlTexCoord2f(u0, 1.0f); rlVertex3f(t0.x, t0.y, t0.z);
            }
        }
        rlEnd();
        rlDrawRenderBatchActive();

        if (hasShader) SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeStrikeBeam(Vector3 groundPos, float height, float width, float t01, VFX_StrikeBeamVariant variant)
{
    VFX_StrikeBeamConfig cfg = VFX_StrikeBeam_DefaultConfig();
    cfg.variant = variant;
    if (height > 0.2f) cfg.height = height;
    if (width > 0.1f) cfg.width = width;
    VFX_ComposeStrikeBeamEx(groundPos, t01, &cfg);
}

int VFX_StrikeBeam_SpawnEx(Vector3 groundPos, const VFX_StrikeBeamConfig *cfg, float duration)
{
    int slot = -1;
    for (int i = 0; i < SB_MAX_INST; i++) {
        if (!s_strikeBeams[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    s_strikeBeams[slot].active = true;
    s_strikeBeams[slot].groundPos = groundPos;
    s_strikeBeams[slot].cfg = cfg ? *cfg : VFX_StrikeBeam_DefaultConfig();
    s_strikeBeams[slot].elapsed = 0.0f;
    s_strikeBeams[slot].duration = (duration > 0.05f) ? duration : 0.95f;

    VFX_StrikeBeamVariant v = s_strikeBeams[slot].cfg.variant;
    if ((int)v < 0 || v >= VFX_STRIKE_BEAM_VARIANT_COUNT) v = VFX_STRIKE_BEAM_TAIJI_WHITE;
    VFXLight_Spawn((Vector3){ groundPos.x, groundPos.y + 0.55f, groundPos.z },
                   k_strikeBeamStyles[v].lightColor,
                   s_strikeBeams[slot].cfg.width * 2.4f + 2.2f,
                   s_strikeBeams[slot].duration * 0.65f, 0.92f);
    return slot;
}

int VFX_StrikeBeam_Spawn(Vector3 groundPos, float height, float width, float duration, VFX_StrikeBeamVariant variant)
{
    VFX_StrikeBeamConfig cfg = VFX_StrikeBeam_DefaultConfig();
    cfg.variant = variant;
    if (height > 0.2f) cfg.height = height;
    if (width > 0.1f) cfg.width = width;
    return VFX_StrikeBeam_SpawnEx(groundPos, &cfg, duration);
}

void VFX_StrikeBeam_Kill(int handle)
{
    if (handle >= 0 && handle < SB_MAX_INST) s_strikeBeams[handle].active = false;
}

void VC_StrikeBeam_Update(float dt)
{
    for (int i = 0; i < SB_MAX_INST; i++) {
        if (!s_strikeBeams[i].active) continue;
        s_strikeBeams[i].elapsed += dt;
        if (s_strikeBeams[i].elapsed >= s_strikeBeams[i].duration) {
            s_strikeBeams[i].active = false;
        }
    }
}

void VC_StrikeBeam_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < SB_MAX_INST; i++) {
        if (!s_strikeBeams[i].active) continue;
        float t01 = s_strikeBeams[i].elapsed / s_strikeBeams[i].duration;
        VFX_ComposeStrikeBeamEx(s_strikeBeams[i].groundPos, t01, &s_strikeBeams[i].cfg);
    }
}
