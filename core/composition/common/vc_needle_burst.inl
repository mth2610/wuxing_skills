// ── Common Primary: 360-Degree Ground / Plane Needle Starburst ──────────────
// Decomposed from "Nong Mac Hoan The" Layer 8B (starburstMaterial).
// Crisp 360-degree dual-frequency needle spikes with periodic azimuth ray-length
// variation, rapid radial expansion, central flash hub, and dual-pass shading.

#define NB_MAX_INST      12
#define NB_SLICES        48
#define NB_RINGS         8
#define NB_SAMPLE_RINGS  4
#define NB_SAMPLES       16

typedef struct {
    bool active;
    Vector3 center;
    Vector3 normal;
    VFX_NeedleBurstConfig cfg;
    float elapsed;
    float duration;
} VC_NeedleBurstInst;

typedef struct {
    Vector3 shadowColor;
    Vector3 bodyColor;
    Vector3 coreColor;
    float emissionGain;
    float rayScale;
} VC_NeedleBurstStyle;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int coreColorLoc;
    int motionLoc;
    int renderLoc;
    bool attempted;
    bool loaded;
} VC_NeedleBurstShader;

static VC_NeedleBurstInst s_needleBursts[NB_MAX_INST] = {0};
static VC_NeedleBurstShader s_needleBurstShader = {0};
static VFX_NeedleBurstConfig s_liveNeedleBurstCfg;
static bool s_liveNeedleBurstInit = false;

static const char *const k_needleBurstNames[VFX_NEEDLE_VARIANT_COUNT] = {
    "TAIJI MONO NEEDLES",
    "SWORD QI STAR",
    "THUNDER SPIKES",
    "SOLAR GOLD RAY",
    "VENOM SPINES",
    "FROST CRYSTAL"
};

static const VC_NeedleBurstStyle k_needleBurstStyles[VFX_NEEDLE_VARIANT_COUNT] = {
    // TAIJI_MONO: deep slate calligraphy carrier + crisp rice-white needle spikes
    { { 0.04f, 0.05f, 0.08f }, { 0.22f, 0.26f, 0.34f }, { 0.98f, 0.99f, 1.00f }, 2.45f, 1.00f },
    // SWORD_QI: deep jade-indigo sheath + luminous steel-cyan sword rays
    { { 0.06f, 0.16f, 0.24f }, { 0.28f, 0.72f, 0.88f }, { 0.85f, 0.99f, 1.00f }, 2.95f, 0.95f },
    // THUNDER: storm violet sheath + high-frequency electric azure-purple spikes
    { { 0.12f, 0.06f, 0.24f }, { 0.42f, 0.54f, 0.96f }, { 0.86f, 0.92f, 1.00f }, 3.10f, 1.25f },
    // GOLD_FLARE: roasted umber sheath + solar imperial gold spikes
    { { 0.22f, 0.10f, 0.02f }, { 0.86f, 0.56f, 0.14f }, { 1.00f, 0.94f, 0.62f }, 2.90f, 0.90f },
    // VENOM_SPINES: dark obsidian-jade sheath + toxic chartreuse fang needles
    { { 0.03f, 0.10f, 0.06f }, { 0.14f, 0.56f, 0.22f }, { 0.58f, 1.00f, 0.42f }, 2.75f, 1.10f },
    // FROST_CRYSTAL: deep sapphire shadow carrier + glacier body + crisp frost-white crystal spikes
    { { 0.04f, 0.10f, 0.22f }, { 0.34f, 0.74f, 0.96f }, { 0.94f, 0.99f, 1.00f }, 2.55f, 1.05f },
};

const char *VFX_NeedleBurstVariant_Name(VFX_NeedleBurstVariant v)
{
    if ((int)v < 0 || v >= VFX_NEEDLE_VARIANT_COUNT) return k_needleBurstNames[0];
    return k_needleBurstNames[v];
}

VFX_NeedleBurstConfig VFX_NeedleBurst_DefaultConfig(void)
{
    VFX_NeedleBurstConfig cfg = {
        .variant = VFX_NEEDLE_TAIJI_MONO,
        .radius = 1.35f,
        .rayDensity = 0.65f,
        .intensity = 1.50f,
        .coreGlow = 0.10f,
        .seed = 1.73f
    };
    return cfg;
}

VFX_NeedleBurstConfig *VFX_NeedleBurst_GetLiveConfig(void)
{
    if (!s_liveNeedleBurstInit) {
        s_liveNeedleBurstCfg = VFX_NeedleBurst_DefaultConfig();
        s_liveNeedleBurstInit = true;
    }
    return &s_liveNeedleBurstCfg;
}

int VFX_NeedleBurst_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_NeedleBurstConfig *c = (VFX_NeedleBurstConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Needle Burst", .type = VFX_PARAM_ENUM,
            .valPtr = &c->variant, .minInt = 0, .maxInt = VFX_NEEDLE_VARIANT_COUNT - 1,
            .enumNames = k_needleBurstNames, .enumCount = VFX_NEEDLE_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Needle Burst", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.6f, .maxFloat = 12.0f, .stepFloat = 0.25f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Ray Density", .group = "Needle Burst", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->rayDensity, .minFloat = 0.4f, .maxFloat = 2.0f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Intensity", .group = "Needle Burst", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->intensity, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Core Glow", .group = "Needle Burst", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->coreGlow, .minFloat = 0.0f, .maxFloat = 2.0f, .stepFloat = 0.1f
        };
    }
    return n;
}

static bool NeedleBurst_EnsureShader(void)
{
    if (!s_needleBurstShader.attempted) {
        s_needleBurstShader.attempted = true;
        s_needleBurstShader.shader = ResourceManager_LoadShader(
            "core/shaders/needle_burst.vs",
            "core/shaders/needle_burst.fs");
        if (s_needleBurstShader.shader.id > 0) {
            s_needleBurstShader.shadowColorLoc = GetShaderLocation(s_needleBurstShader.shader, "u_shadowColor");
            s_needleBurstShader.bodyColorLoc   = GetShaderLocation(s_needleBurstShader.shader, "u_bodyColor");
            s_needleBurstShader.coreColorLoc   = GetShaderLocation(s_needleBurstShader.shader, "u_coreColor");
            s_needleBurstShader.motionLoc      = GetShaderLocation(s_needleBurstShader.shader, "u_motion");
            s_needleBurstShader.renderLoc      = GetShaderLocation(s_needleBurstShader.shader, "u_render");
            s_needleBurstShader.loaded = true;
        }
    }
    return s_needleBurstShader.loaded;
}

static float NeedleBurst_SampleTerrainY(const float grid[NB_SAMPLE_RINGS + 1][NB_SAMPLES],
                                          float rNorm, float sliceRatio)
{
    float wrapped = sliceRatio - floorf(sliceRatio);
    float fIdx = wrapped * (float)NB_SAMPLES;
    int i0 = ((int)floorf(fIdx)) % NB_SAMPLES;
    int i1 = (i0 + 1) % NB_SAMPLES;
    float aFrac = fIdx - floorf(fIdx);

    float rf = fmaxf(0.0f, fminf(1.0f, rNorm)) * (float)NB_SAMPLE_RINGS;
    int r0 = (int)floorf(rf);
    if (r0 >= NB_SAMPLE_RINGS) r0 = NB_SAMPLE_RINGS - 1;
    int r1 = r0 + 1;
    float rFrac = rf - (float)r0;

    float h0 = grid[r0][i0] + (grid[r0][i1] - grid[r0][i0]) * aFrac;
    float h1 = grid[r1][i0] + (grid[r1][i1] - grid[r1][i0]) * aFrac;
    return h0 + (h1 - h0) * rFrac;
}

static void NeedleBurst_DrawPlane(Vector3 center, Vector3 normal, float radius)
{
    Vector3 n = (Vector3LengthSqr(normal) > 1e-6f) ? Vector3Normalize(normal) : (Vector3){0.0f, 1.0f, 0.0f};
    if (n.y > 0.7f) {
        // Ground-aligned burst: conform radially to real terrain heightfield so outer rays never clip hills
        float g0 = VFX_GroundHeightFromMap(center.x, center.z, NULL);
        float baseY = (g0 > -1000.0f ? g0 : center.y) + 0.075f;
        if (center.y > baseY + 0.25f) baseY = center.y + 0.075f;

        float gridH[NB_SAMPLE_RINGS + 1][NB_SAMPLES];
        for (int s = 0; s < NB_SAMPLES; s++) gridH[0][s] = baseY;
        for (int ri = 1; ri <= NB_SAMPLE_RINGS; ri++) {
            float rr = radius * ((float)ri / (float)NB_SAMPLE_RINGS);
            for (int s = 0; s < NB_SAMPLES; s++) {
                float a = ((float)s / (float)NB_SAMPLES) * (2.0f * PI);
                float gh = VFX_GroundHeightFromMap(center.x + cosf(a) * rr, center.z + sinf(a) * rr, NULL);
                gridH[ri][s] = (gh > -1000.0f && gh > baseY - 2.0f) ? (gh + 0.075f) : baseY;
            }
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        for (int ri = 0; ri < NB_RINGS; ri++) {
            float r0n = (float)ri / (float)NB_RINGS;
            float r1n = (float)(ri + 1) / (float)NB_RINGS;
            float r0 = r0n * radius;
            float r1 = r1n * radius;
            for (int s = 0; s < NB_SLICES; s++) {
                float u0 = (float)s / (float)NB_SLICES;
                float u1 = (float)(s + 1) / (float)NB_SLICES;
                float a0 = u0 * (2.0f * PI);
                float a1 = u1 * (2.0f * PI);
                float c0 = cosf(a0), s0 = sinf(a0);
                float c1 = cosf(a1), s1 = sinf(a1);

                float y00 = NeedleBurst_SampleTerrainY(gridH, r0n, u0);
                float y01 = NeedleBurst_SampleTerrainY(gridH, r0n, u1);
                float y10 = NeedleBurst_SampleTerrainY(gridH, r1n, u0);
                float y11 = NeedleBurst_SampleTerrainY(gridH, r1n, u1);

                Vector3 p00 = { center.x + c0 * r0, y00, center.z + s0 * r0 };
                Vector3 p01 = { center.x + c1 * r0, y01, center.z + s1 * r0 };
                Vector3 p10 = { center.x + c0 * r1, y10, center.z + s0 * r1 };
                Vector3 p11 = { center.x + c1 * r1, y11, center.z + s1 * r1 };

                float uv00x = 0.5f + 0.5f * c0 * r0n, uv00y = 0.5f + 0.5f * s0 * r0n;
                float uv01x = 0.5f + 0.5f * c1 * r0n, uv01y = 0.5f + 0.5f * s1 * r0n;
                float uv10x = 0.5f + 0.5f * c0 * r1n, uv10y = 0.5f + 0.5f * s0 * r1n;
                float uv11x = 0.5f + 0.5f * c1 * r1n, uv11y = 0.5f + 0.5f * s1 * r1n;

                rlTexCoord2f(uv00x, uv00y); rlVertex3f(p00.x, p00.y, p00.z);
                rlTexCoord2f(uv10x, uv10y); rlVertex3f(p10.x, p10.y, p10.z);
                rlTexCoord2f(uv11x, uv11y); rlVertex3f(p11.x, p11.y, p11.z);

                rlTexCoord2f(uv00x, uv00y); rlVertex3f(p00.x, p00.y, p00.z);
                rlTexCoord2f(uv11x, uv11y); rlVertex3f(p11.x, p11.y, p11.z);
                rlTexCoord2f(uv01x, uv01y); rlVertex3f(p01.x, p01.y, p01.z);
            }
        }
        rlEnd();
        return;
    }

    Vector3 axisA, axisB;
    VC_PlaneFrame(n, &axisA, &axisB);
    Vector3 c = Vector3Add(center, Vector3Scale(n, 0.05f));

    rlSetTexture(0);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 255, 255, 255);
    rlNormal3f(n.x, n.y, n.z);

    for (int i = 0; i < NB_SLICES; i++) {
        float a0 = ((float)i / (float)NB_SLICES) * (2.0f * PI);
        float a1 = ((float)(i + 1) / (float)NB_SLICES) * (2.0f * PI);
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);

        Vector3 p1 = Vector3Add(c, Vector3Add(Vector3Scale(axisA, c0 * radius), Vector3Scale(axisB, s0 * radius)));
        Vector3 p2 = Vector3Add(c, Vector3Add(Vector3Scale(axisA, c1 * radius), Vector3Scale(axisB, s1 * radius)));

        rlTexCoord2f(0.5f, 0.5f);               rlVertex3f(c.x, c.y, c.z);
        rlTexCoord2f(0.5f + 0.5f * c0, 0.5f + 0.5f * s0); rlVertex3f(p1.x, p1.y, p1.z);
        rlTexCoord2f(0.5f + 0.5f * c1, 0.5f + 0.5f * s1); rlVertex3f(p2.x, p2.y, p2.z);
    }
    rlEnd();
}

void VFX_ComposeNeedleBurstEx(Vector3 center, Vector3 normal, float t01, const VFX_NeedleBurstConfig *cfgPtr)
{
    VFX_NeedleBurstConfig cfg = cfgPtr ? *cfgPtr : VFX_NeedleBurst_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if ((int)cfg.variant < 0 || cfg.variant >= VFX_NEEDLE_VARIANT_COUNT)
        cfg.variant = VFX_NEEDLE_TAIJI_MONO;
    if (cfg.radius < 0.25f) cfg.radius = 0.25f;

    VC_NeedleBurstStyle st = k_needleBurstStyles[cfg.variant];
    float ageSec = t01 * 1.2f;
    // HTML starburstMesh scales lerp(2.0, 5.4, smoothstep(0.03, 0.26, t))
    float s = (t01 - 0.03f) / (0.26f - 0.03f);
    if (s < 0.0f) s = 0.0f;
    if (s > 1.0f) s = 1.0f;
    s = s * s * (3.0f - 2.0f * s);
    float drawRadius = cfg.radius * (0.37f + 0.63f * s);
    bool hasShader = NeedleBurst_EnsureShader();

    for (int pass = 0; pass < 2; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_needleBurstShader.shader);
            float shadow[3] = { st.shadowColor.x, st.shadowColor.y, st.shadowColor.z };
            float body[3]   = { st.bodyColor.x,   st.bodyColor.y,   st.bodyColor.z };
            float core[3]   = { st.coreColor.x,   st.coreColor.y,   st.coreColor.z };
            float motion[4] = { t01, ageSec, st.rayScale * cfg.rayDensity, cfg.seed };
            float render[4] = { cfg.intensity, st.emissionGain * cfg.intensity, (pass == 0) ? 0.0f : 1.0f, cfg.coreGlow };
            if (s_needleBurstShader.shadowColorLoc >= 0) SetShaderValue(s_needleBurstShader.shader, s_needleBurstShader.shadowColorLoc, shadow, SHADER_UNIFORM_VEC3);
            if (s_needleBurstShader.bodyColorLoc >= 0)   SetShaderValue(s_needleBurstShader.shader, s_needleBurstShader.bodyColorLoc, body, SHADER_UNIFORM_VEC3);
            if (s_needleBurstShader.coreColorLoc >= 0)   SetShaderValue(s_needleBurstShader.shader, s_needleBurstShader.coreColorLoc, core, SHADER_UNIFORM_VEC3);
            if (s_needleBurstShader.motionLoc >= 0)      SetShaderValue(s_needleBurstShader.shader, s_needleBurstShader.motionLoc, motion, SHADER_UNIFORM_VEC4);
            if (s_needleBurstShader.renderLoc >= 0)      SetShaderValue(s_needleBurstShader.shader, s_needleBurstShader.renderLoc, render, SHADER_UNIFORM_VEC4);
        }

        NeedleBurst_DrawPlane(center, normal, drawRadius);
        rlDrawRenderBatchActive();

        if (hasShader) SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeNeedleBurst(Vector3 center, Vector3 normal, float radius, float t01, VFX_NeedleBurstVariant variant)
{
    VFX_NeedleBurstConfig cfg = VFX_NeedleBurst_DefaultConfig();
    cfg.variant = variant;
    if (radius > 0.1f) cfg.radius = radius;
    VFX_ComposeNeedleBurstEx(center, normal, t01, &cfg);
}

int VFX_NeedleBurst_SpawnEx(Vector3 center, Vector3 normal, const VFX_NeedleBurstConfig *cfg, float duration)
{
    int slot = -1;
    for (int i = 0; i < NB_MAX_INST; i++) {
        if (!s_needleBursts[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    s_needleBursts[slot].active = true;
    s_needleBursts[slot].center = center;
    s_needleBursts[slot].normal = normal;
    s_needleBursts[slot].cfg = cfg ? *cfg : VFX_NeedleBurst_DefaultConfig();
    s_needleBursts[slot].elapsed = 0.0f;
    s_needleBursts[slot].duration = (duration > 0.05f) ? duration : 0.72f;
    return slot;
}

int VFX_NeedleBurst_Spawn(Vector3 center, Vector3 normal, float radius, float duration, VFX_NeedleBurstVariant variant)
{
    VFX_NeedleBurstConfig cfg = VFX_NeedleBurst_DefaultConfig();
    cfg.variant = variant;
    if (radius > 0.1f) cfg.radius = radius;
    return VFX_NeedleBurst_SpawnEx(center, normal, &cfg, duration);
}

void VFX_NeedleBurst_Kill(int handle)
{
    if (handle >= 0 && handle < NB_MAX_INST) s_needleBursts[handle].active = false;
}

void VC_NeedleBurst_Update(float dt)
{
    for (int i = 0; i < NB_MAX_INST; i++) {
        if (!s_needleBursts[i].active) continue;
        s_needleBursts[i].elapsed += dt;
        if (s_needleBursts[i].elapsed >= s_needleBursts[i].duration) {
            s_needleBursts[i].active = false;
        }
    }
}

void VC_NeedleBurst_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < NB_MAX_INST; i++) {
        if (!s_needleBursts[i].active) continue;
        float t01 = s_needleBursts[i].elapsed / s_needleBursts[i].duration;
        VFX_ComposeNeedleBurstEx(s_needleBursts[i].center, s_needleBursts[i].normal,
                                 t01, &s_needleBursts[i].cfg);
    }
}
