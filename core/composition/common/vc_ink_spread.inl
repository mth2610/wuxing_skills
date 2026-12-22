// ── Common Primary: Unified Ink Spread & Blooming Qi Vortex Wash ───────────
// Decomposed & merged from "Nong Mac Hoan The" Layer 2 (inkSmokeMaterial) + Layer 3A (qiVortexMaterial).
// Supports non-blooming sumi-e washes AND dual-pass HDR blooming filigree / Qi swirl variants,
// terrain-conforming discs on ground (normal.y > 0.7), or normal-aligned discs on walls/parries.

#define INK_SPREAD_MAX          12
#define INK_SPREAD_SLICES       64
#define INK_SPREAD_RINGS        10
#define INK_SPREAD_SAMPLE_RINGS 4
#define INK_SPREAD_SAMPLES      16

typedef struct {
    bool active;
    Vector3 center;
    Vector3 normal;
    VFX_InkSpreadConfig cfg;
    float elapsed;
    float duration;
} VC_InkSpreadInst;

typedef struct {
    Vector3 coreColor;
    Vector3 midColor;
    Vector3 rimColor;
    Vector3 glowColor;
    float defaultDensity;
    float defaultEmission;
    float defaultQiSwirl;
} VC_InkSpreadStyle;

typedef struct {
    Shader shader;
    int coreColorLoc;
    int midColorLoc;
    int rimColorLoc;
    int glowColorLoc;
    int motionLoc;
    int paramsLoc;
    int bloomLoc;
    bool attempted;
    bool loaded;
} VC_InkSpreadShader;

static VC_InkSpreadInst s_inkSpreads[INK_SPREAD_MAX] = {0};
static VC_InkSpreadShader s_inkSpreadShader = {0};
static VFX_InkSpreadConfig s_liveInkSpreadCfg;
static bool s_liveInkSpreadInit = false;

static const char *const k_inkSpreadNames[VFX_INK_VARIANT_COUNT] = {
    "SUMI-E THICK",
    "PALE INK MIST",
    "CRIMSON LOTUS BLOOM",
    "GOLD GILDED INK",
    "TAIJI QI SWIRL",
    "AZURE QI VORTEX",
    "HOLY BLOOM",
    "VENOM MIASMA",
    "SOLAR EMBER WASH",
    "GLACIAL FROST",
    "COBALT INK MIST"
};

static const VC_InkSpreadStyle k_inkSpreadStyles[VFX_INK_VARIANT_COUNT] = {
    // SUMI_E_THICK: pure sumi-e ink ground wash (no emission/bloom by default)
    { { 0.015f, 0.018f, 0.017f }, { 0.180f, 0.200f, 0.190f }, { 0.260f, 0.285f, 0.275f }, { 0.30f, 0.34f, 0.36f }, 1.00f, 0.00f, 0.00f },
    // PALE_MIST: lighter watery sumi dilution
    { { 0.070f, 0.080f, 0.095f }, { 0.230f, 0.255f, 0.285f }, { 0.380f, 0.420f, 0.460f }, { 0.55f, 0.62f, 0.70f }, 0.78f, 0.00f, 0.00f },
    // CRIMSON_BLOOD: dark coagulated ink + glowing scarlet lotus veins (HDR bloom)
    { { 0.035f, 0.008f, 0.012f }, { 0.180f, 0.022f, 0.034f }, { 0.720f, 0.140f, 0.120f }, { 1.00f, 0.36f, 0.22f }, 0.96f, 2.65f, 0.15f },
    // GOLDEN_OBSIDIAN: jet pitch ink + molten gold calligraphy filigree (HDR bloom)
    { { 0.014f, 0.014f, 0.017f }, { 0.085f, 0.072f, 0.048f }, { 0.850f, 0.580f, 0.160f }, { 1.00f, 0.88f, 0.44f }, 1.00f, 3.15f, 0.25f },
    // TAIJI_QI_SWIRL: HTML Layer 3A log-spiral white-jade Qi ridges over slate ink wake (HDR bloom)
    { { 0.018f, 0.022f, 0.030f }, { 0.090f, 0.105f, 0.135f }, { 0.450f, 0.520f, 0.600f }, { 0.94f, 0.98f, 1.00f }, 0.96f, 2.85f, 0.90f },
    // AZURE_VORTEX: midnight indigo ink wash + electric cyan-jade Qi vortex (HDR bloom)
    { { 0.015f, 0.035f, 0.065f }, { 0.060f, 0.150f, 0.260f }, { 0.240f, 0.720f, 0.940f }, { 0.68f, 0.96f, 1.00f }, 0.96f, 3.25f, 0.78f },
    // HOLY_BLOOM: burnished bronze-amber ink wash + Imperial Gold Qi bloom matching VC_MAT_HOLY (HDR bloom)
    { { 0.065f, 0.045f, 0.016f }, { 0.340f, 0.235f, 0.072f }, { 0.895f, 0.720f, 0.298f }, { 1.00f, 0.935f, 0.605f }, 1.08f, 2.95f, 0.28f },
    // VENOM_MIASMA: abyssal obsidian-jade ink wash + bioluminescent chartreuse-venom Qi spirals (HDR bloom)
    { { 0.014f, 0.042f, 0.026f }, { 0.055f, 0.195f, 0.088f }, { 0.260f, 0.780f, 0.310f }, { 0.56f, 1.000f, 0.420f }, 1.04f, 2.85f, 0.42f },
    // SOLAR_EMBER: charred-ash ink carrier + vermilion-crimson & solar white-gold thermal veins (HDR bloom)
    { { 0.032f, 0.014f, 0.012f }, { 0.280f, 0.060f, 0.020f }, { 0.880f, 0.260f, 0.060f }, { 1.00f, 0.820f, 0.380f }, 1.06f, 2.90f, 0.36f },
    // GLACIAL_FROST: deep glacier-navy carrier for bright-bg darken% + pale frost-silver rime swirl (C11 safe)
    { { 0.025f, 0.060f, 0.115f }, { 0.120f, 0.280f, 0.440f }, { 0.480f, 0.840f, 0.980f }, { 0.86f, 0.970f, 1.000f }, 0.90f, 1.45f, 0.55f },
    // COBALT_MIST: velvety deep royal-cobalt ink smoke bed with ZERO bright white snail spirals (Độc Cô Cửu Kiếm)
    { { 0.006f, 0.018f, 0.065f }, { 0.016f, 0.068f, 0.240f }, { 0.065f, 0.260f, 0.680f }, { 0.20f, 0.580f, 0.960f }, 0.92f, 0.55f, 0.00f },
};

static float InkSpread_Smoothstep(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

const char *VFX_InkSpreadVariant_Name(VFX_InkSpreadVariant v)
{
    if ((int)v < 0 || v >= VFX_INK_VARIANT_COUNT) return k_inkSpreadNames[0];
    return k_inkSpreadNames[v];
}

VFX_InkSpreadConfig VFX_InkSpread_DefaultConfig(void)
{
    VFX_InkSpreadConfig cfg = {
        .variant = VFX_INK_SUMI_E_THICK,
        .radius = 3.75f,
        .swirl = 1.00f,
        .density = 1.25f,
        .speed = 0.70f,
        .emission = 0.80f,
        .qiSwirl = 0.10f,
        .inward = false,
        .seed = 2.17f
    };
    return cfg;
}

VFX_InkSpreadConfig *VFX_InkSpread_GetLiveConfig(void)
{
    if (!s_liveInkSpreadInit) {
        s_liveInkSpreadCfg = VFX_InkSpread_DefaultConfig();
        s_liveInkSpreadInit = true;
    }
    return &s_liveInkSpreadCfg;
}

int VFX_InkSpread_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_InkSpreadConfig *c = (VFX_InkSpreadConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Ink Spread", .type = VFX_PARAM_ENUM,
            .valPtr = &c->variant, .minInt = 0, .maxInt = VFX_INK_VARIANT_COUNT - 1,
            .enumNames = k_inkSpreadNames, .enumCount = VFX_INK_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Ink Spread", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 1.5f, .maxFloat = 14.0f, .stepFloat = 0.25f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl", .group = "Ink Spread", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->swirl, .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Density", .group = "Ink Spread", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->density, .minFloat = 0.2f, .maxFloat = 1.8f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Speed", .group = "Ink Spread", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->speed, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Emission", .group = "Ink Spread", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->emission, .minFloat = 0.0f, .maxFloat = 3.5f, .stepFloat = 0.2f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Qi Swirl", .group = "Ink Spread", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->qiSwirl, .minFloat = 0.0f, .maxFloat = 1.0f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Inward", .group = "Ink Spread", .type = VFX_PARAM_BOOL,
            .valPtr = &c->inward
        };
    }
    return n;
}

static bool InkSpread_EnsureShader(void)
{
    if (!s_inkSpreadShader.attempted) {
        s_inkSpreadShader.attempted = true;
        s_inkSpreadShader.shader = ResourceManager_LoadShader(
            "core/shaders/ink_spread.vs",
            "core/shaders/ink_spread.fs");
        if (s_inkSpreadShader.shader.id > 0) {
            s_inkSpreadShader.coreColorLoc = GetShaderLocation(s_inkSpreadShader.shader, "u_coreColor");
            s_inkSpreadShader.midColorLoc  = GetShaderLocation(s_inkSpreadShader.shader, "u_midColor");
            s_inkSpreadShader.rimColorLoc  = GetShaderLocation(s_inkSpreadShader.shader, "u_rimColor");
            s_inkSpreadShader.glowColorLoc = GetShaderLocation(s_inkSpreadShader.shader, "u_glowColor");
            s_inkSpreadShader.motionLoc    = GetShaderLocation(s_inkSpreadShader.shader, "u_motion");
            s_inkSpreadShader.paramsLoc    = GetShaderLocation(s_inkSpreadShader.shader, "u_params");
            s_inkSpreadShader.bloomLoc     = GetShaderLocation(s_inkSpreadShader.shader, "u_bloom");
            s_inkSpreadShader.loaded = true;
        }
    }
    return s_inkSpreadShader.loaded;
}

static float InkSpread_SampleTerrainY(const float grid[INK_SPREAD_SAMPLE_RINGS + 1][INK_SPREAD_SAMPLES],
                                        float rNorm, float sliceRatio)
{
    float wrapped = sliceRatio - floorf(sliceRatio);
    float fIdx = wrapped * (float)INK_SPREAD_SAMPLES;
    int i0 = ((int)floorf(fIdx)) % INK_SPREAD_SAMPLES;
    int i1 = (i0 + 1) % INK_SPREAD_SAMPLES;
    float aFrac = fIdx - floorf(fIdx);

    float rf = fmaxf(0.0f, fminf(1.0f, rNorm)) * (float)INK_SPREAD_SAMPLE_RINGS;
    int r0 = (int)floorf(rf);
    if (r0 >= INK_SPREAD_SAMPLE_RINGS) r0 = INK_SPREAD_SAMPLE_RINGS - 1;
    int r1 = r0 + 1;
    float rFrac = rf - (float)r0;

    float h0 = grid[r0][i0] + (grid[r0][i1] - grid[r0][i0]) * aFrac;
    float h1 = grid[r1][i0] + (grid[r1][i1] - grid[r1][i0]) * aFrac;
    return h0 + (h1 - h0) * rFrac;
}

void VFX_ComposeInkSpreadNormalEx(Vector3 center, Vector3 normal, float t01, const VFX_InkSpreadConfig *cfgPtr)
{
    VFX_InkSpreadConfig cfg = cfgPtr ? *cfgPtr : VFX_InkSpread_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if ((int)cfg.variant < 0 || cfg.variant >= VFX_INK_VARIANT_COUNT)
        cfg.variant = VFX_INK_SUMI_E_THICK;
    if (cfg.radius < 0.35f) cfg.radius = 0.35f;

    Vector3 n = (Vector3LengthSqr(normal) > 1e-6f) ? Vector3Normalize(normal) : (Vector3){0.0f, 1.0f, 0.0f};
    bool groundAligned = (fabsf(n.y) > 0.7f);
    if (groundAligned && n.y < 0.0f) n = Vector3Negate(n);

    float ageSec = t01 * 3.0f * (cfg.speed > 0.05f ? cfg.speed : 1.0f);
    VC_InkSpreadStyle st = k_inkSpreadStyles[cfg.variant];

    float scaleR = cfg.radius / 7.6f;
    float minExpandR = 2.2f * scaleR;
    float expCurve = cfg.inward ? (1.0f - powf(t01, 1.4f)) : powf(t01, 0.48f);
    float expandR = minExpandR + (cfg.radius - minExpandR) * expCurve;
    float meshR = fmaxf(cfg.radius, expandR + 1.85f * scaleR);
    float dissolve = InkSpread_Smoothstep(0.60f, 0.96f, t01);

    float emissionGain = st.defaultEmission * cfg.emission;
    float qiMix = fmaxf(st.defaultQiSwirl, cfg.qiSwirl);

    float gridH[INK_SPREAD_SAMPLE_RINGS + 1][INK_SPREAD_SAMPLES];
    Vector3 axisA = {1.0f, 0.0f, 0.0f}, axisB = {0.0f, 0.0f, 1.0f};

    if (groundAligned) {
        float g0 = VFX_GroundHeightFromMap(center.x, center.z, NULL);
        float baseGroundY = (g0 > -1000.0f ? g0 : center.y) + 0.065f;
        if (center.y > baseGroundY + 0.25f) baseGroundY = center.y + 0.065f;
        for (int s = 0; s < INK_SPREAD_SAMPLES; s++) gridH[0][s] = baseGroundY;
        for (int ri = 1; ri <= INK_SPREAD_SAMPLE_RINGS; ri++) {
            float rr = meshR * ((float)ri / (float)INK_SPREAD_SAMPLE_RINGS);
            for (int s = 0; s < INK_SPREAD_SAMPLES; s++) {
                float a = ((float)s / (float)INK_SPREAD_SAMPLES) * (2.0f * PI);
                float gh = VFX_GroundHeightFromMap(center.x + cosf(a) * rr, center.z + sinf(a) * rr, NULL);
                gridH[ri][s] = (gh > -1000.0f && gh > baseGroundY - 2.0f) ? (gh + 0.065f) : baseGroundY;
            }
        }
    } else {
        VC_PlaneFrame(n, &axisA, &axisB);
    }

    bool hasShader = InkSpread_EnsureShader();
    int passCount = (hasShader && emissionGain > 0.001f) ? 2 : 1;

    for (int pass = 0; pass < passCount; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_inkSpreadShader.shader);
            float core[3] = { st.coreColor.x, st.coreColor.y, st.coreColor.z };
            float mid[3]  = { st.midColor.x,  st.midColor.y,  st.midColor.z };
            float rim[3]  = { st.rimColor.x,  st.rimColor.y,  st.rimColor.z };
            float glow[3] = { st.glowColor.x, st.glowColor.y, st.glowColor.z };
            float motion[4] = { t01, ageSec, cfg.swirl, meshR };
            float params[4] = { cfg.density * st.defaultDensity, expandR, cfg.seed, dissolve };
            float bloom[4]  = { emissionGain, qiMix, (float)pass, cfg.inward ? 1.0f : 0.0f };
            if (s_inkSpreadShader.coreColorLoc >= 0) SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.coreColorLoc, core, SHADER_UNIFORM_VEC3);
            if (s_inkSpreadShader.midColorLoc >= 0)  SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.midColorLoc, mid, SHADER_UNIFORM_VEC3);
            if (s_inkSpreadShader.rimColorLoc >= 0)  SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.rimColorLoc, rim, SHADER_UNIFORM_VEC3);
            if (s_inkSpreadShader.glowColorLoc >= 0) SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.glowColorLoc, glow, SHADER_UNIFORM_VEC3);
            if (s_inkSpreadShader.motionLoc >= 0)    SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.motionLoc, motion, SHADER_UNIFORM_VEC4);
            if (s_inkSpreadShader.paramsLoc >= 0)    SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.paramsLoc, params, SHADER_UNIFORM_VEC4);
            if (s_inkSpreadShader.bloomLoc >= 0)     SetShaderValue(s_inkSpreadShader.shader, s_inkSpreadShader.bloomLoc, bloom, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(n.x, n.y, n.z);

        for (int ri = 0; ri < INK_SPREAD_RINGS; ri++) {
            float r0n = (float)ri / (float)INK_SPREAD_RINGS;
            float r1n = (float)(ri + 1) / (float)INK_SPREAD_RINGS;
            float r0 = r0n * meshR;
            float r1 = r1n * meshR;
            for (int s = 0; s < INK_SPREAD_SLICES; s++) {
                float u0 = (float)s / (float)INK_SPREAD_SLICES;
                float u1 = (float)(s + 1) / (float)INK_SPREAD_SLICES;
                float a0 = u0 * (2.0f * PI);
                float a1 = u1 * (2.0f * PI);
                float c0 = cosf(a0), s0 = sinf(a0);
                float c1 = cosf(a1), s1 = sinf(a1);

                Vector3 p00, p01, p10, p11;
                if (groundAligned) {
                    p00 = (Vector3){ center.x + c0 * r0, InkSpread_SampleTerrainY(gridH, r0n, u0), center.z + s0 * r0 };
                    p01 = (Vector3){ center.x + c1 * r0, InkSpread_SampleTerrainY(gridH, r0n, u1), center.z + s1 * r0 };
                    p10 = (Vector3){ center.x + c0 * r1, InkSpread_SampleTerrainY(gridH, r1n, u0), center.z + s0 * r1 };
                    p11 = (Vector3){ center.x + c1 * r1, InkSpread_SampleTerrainY(gridH, r1n, u1), center.z + s1 * r1 };
                } else {
                    p00 = Vector3Add(center, Vector3Add(Vector3Scale(axisA, c0 * r0), Vector3Scale(axisB, s0 * r0)));
                    p01 = Vector3Add(center, Vector3Add(Vector3Scale(axisA, c1 * r0), Vector3Scale(axisB, s1 * r0)));
                    p10 = Vector3Add(center, Vector3Add(Vector3Scale(axisA, c0 * r1), Vector3Scale(axisB, s0 * r1)));
                    p11 = Vector3Add(center, Vector3Add(Vector3Scale(axisA, c1 * r1), Vector3Scale(axisB, s1 * r1)));
                }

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
        rlDrawRenderBatchActive();

        if (hasShader) SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeInkSpreadEx(Vector3 center, float t01, const VFX_InkSpreadConfig *cfgPtr)
{
    VFX_ComposeInkSpreadNormalEx(center, (Vector3){0.0f, 1.0f, 0.0f}, t01, cfgPtr);
}

void VFX_ComposeInkSpread(Vector3 center, float radius, float t01, VFX_InkSpreadVariant variant)
{
    VFX_InkSpreadConfig cfg = VFX_InkSpread_DefaultConfig();
    cfg.variant = variant;
    cfg.radius = radius > 0.2f ? radius : 7.6f;
    VFX_ComposeInkSpreadNormalEx(center, (Vector3){0.0f, 1.0f, 0.0f}, t01, &cfg);
}

int VFX_InkSpread_SpawnNormalEx(Vector3 center, Vector3 normal, const VFX_InkSpreadConfig *cfg, float duration)
{
    int slot = -1;
    for (int i = 0; i < INK_SPREAD_MAX; i++) {
        if (!s_inkSpreads[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    s_inkSpreads[slot].active = true;
    s_inkSpreads[slot].center = center;
    s_inkSpreads[slot].normal = normal;
    s_inkSpreads[slot].cfg = cfg ? *cfg : VFX_InkSpread_DefaultConfig();
    s_inkSpreads[slot].elapsed = 0.0f;
    s_inkSpreads[slot].duration = (duration > 0.05f) ? duration : 2.6f;
    return slot;
}

int VFX_InkSpread_SpawnEx(Vector3 center, const VFX_InkSpreadConfig *cfg, float duration)
{
    return VFX_InkSpread_SpawnNormalEx(center, (Vector3){0.0f, 1.0f, 0.0f}, cfg, duration);
}

int VFX_InkSpread_Spawn(Vector3 center, float radius, float duration, VFX_InkSpreadVariant variant)
{
    VFX_InkSpreadConfig cfg = VFX_InkSpread_DefaultConfig();
    cfg.variant = variant;
    cfg.radius = radius > 0.2f ? radius : 7.6f;
    return VFX_InkSpread_SpawnEx(center, &cfg, duration);
}

void VFX_InkSpread_Kill(int handle)
{
    if (handle >= 0 && handle < INK_SPREAD_MAX) s_inkSpreads[handle].active = false;
}

void VC_InkSpread_Update(float dt)
{
    for (int i = 0; i < INK_SPREAD_MAX; i++) {
        if (!s_inkSpreads[i].active) continue;
        s_inkSpreads[i].elapsed += dt;
        if (s_inkSpreads[i].elapsed >= s_inkSpreads[i].duration) {
            s_inkSpreads[i].active = false;
        }
    }
}

void VC_InkSpread_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < INK_SPREAD_MAX; i++) {
        if (!s_inkSpreads[i].active) continue;
        float t01 = s_inkSpreads[i].elapsed / s_inkSpreads[i].duration;
        VFX_ComposeInkSpreadNormalEx(s_inkSpreads[i].center, s_inkSpreads[i].normal,
                                     t01, &s_inkSpreads[i].cfg);
    }
}
