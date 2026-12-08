// ── Common Primary: Organic 3D Qi Strand Veils ────────────────────────────────
// Decomposed from "Nong Mac Hoan The" Layer 3B (qiVeilMaterial + buildOrganicVeilGeometry).
// Low cambered 3D vapor-veil sheets sweeping radially from epicenter with traveling
// waves, off-center thick glowing spine (0.32), soft bloom halo, and trailing mist.

#define QS_MAX_INST      10
#define QS_MAX_STRANDS   6
#define QS_SEGS          28

typedef struct {
    bool active;
    Vector3 center;
    VFX_QiStrandsConfig cfg;
    float elapsed;
    float duration;
} VC_QiStrandsInst;

typedef struct {
    float angle;
    float sweep;
    float minR;
    float maxR;
    float baseH;
    float maxH;
    float width;
    float seed;
} VC_QiVeilArcDef;

typedef struct {
    Vector3 shadowColor;
    Vector3 bodyColor;
    Vector3 glowColor;
    float emissionGain;
    float waveAmp;
} VC_QiStrandsStyle;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int glowColorLoc;
    int motionLoc;
    int renderLoc;
    bool attempted;
    bool loaded;
} VC_QiStrandsShader;

static VC_QiStrandsInst s_qiStrands[QS_MAX_INST] = {0};
static VC_QiStrandsShader s_qiStrandsShader = {0};
static VFX_QiStrandsConfig s_liveQiStrandsCfg;
static bool s_liveQiStrandsInit = false;

static const VC_QiVeilArcDef k_qiVeilHtmlDefs[QS_MAX_STRANDS] = {
    { 0.35f, 2.35f, 3.1f, 7.8f, 0.16f, 0.54f, 1.55f, 1.1f },
    { 2.35f, 2.55f, 3.3f, 8.2f, 0.14f, 0.48f, 1.60f, 2.6f },
    { 4.35f, 2.35f, 3.0f, 7.9f, 0.16f, 0.54f, 1.55f, 4.3f },
    { 1.35f, 2.10f, 2.5f, 6.4f, 0.20f, 0.62f, 1.35f, 5.7f },
    { 3.45f, 2.20f, 2.8f, 6.9f, 0.18f, 0.58f, 1.40f, 7.2f },
    { 5.45f, 2.15f, 2.7f, 6.6f, 0.19f, 0.60f, 1.35f, 8.9f },
};

static const char *const k_qiStrandsNames[VFX_QI_STRANDS_VARIANT_COUNT] = {
    "WHITE SUMI-E",
    "DARK INK VEIL",
    "AZURE WIND",
    "GOLD DRAGON",
    "VENOM SILK",
    "GLACIAL WIND"
};

static const VC_QiStrandsStyle k_qiStrandsStyles[VFX_QI_STRANDS_VARIANT_COUNT] = {
    // WHITE_SUMIE: crisp slate ink carrier so bright white Qi veil retains depth & darken% on white backgrounds
    { { 0.05f, 0.07f, 0.10f }, { 0.26f, 0.30f, 0.36f }, { 0.92f, 0.96f, 1.00f }, 1.95f, 1.0f },
    // DARK_INK: pitch charcoal veil with cool silver calligraphy spine
    { { 0.02f, 0.02f, 0.03f }, { 0.14f, 0.16f, 0.20f }, { 0.54f, 0.60f, 0.68f }, 0.72f, 1.1f },
    // AZURE_WIND: deep teal ink wake + vivid jade-cyan qi ribbons
    { { 0.06f, 0.19f, 0.26f }, { 0.22f, 0.56f, 0.70f }, { 0.54f, 0.94f, 1.00f }, 2.40f, 1.0f },
    // GOLD_DRAGON: roasted umber backing + imperial golden silk aura
    { { 0.22f, 0.12f, 0.04f }, { 0.66f, 0.44f, 0.14f }, { 1.00f, 0.85f, 0.44f }, 2.55f, 0.95f },
    // VENOM_SILK: abyssal jade-plum backing + bioluminescent toxic chartreuse silk spine
    { { 0.03f, 0.09f, 0.06f }, { 0.11f, 0.44f, 0.18f }, { 0.52f, 1.00f, 0.38f }, 2.45f, 1.05f },
    // GLACIAL_WIND: dark arctic-indigo backing + ice-slate body + crisp hoarfrost-white spine
    { { 0.03f, 0.08f, 0.18f }, { 0.24f, 0.56f, 0.78f }, { 0.88f, 0.97f, 1.00f }, 2.15f, 0.95f },
};

const char *VFX_QiStrandsVariant_Name(VFX_QiStrandsVariant v)
{
    if ((int)v < 0 || v >= VFX_QI_STRANDS_VARIANT_COUNT) return k_qiStrandsNames[0];
    return k_qiStrandsNames[v];
}

VFX_QiStrandsConfig VFX_QiStrands_DefaultConfig(void)
{
    VFX_QiStrandsConfig cfg = {
        .variant = VFX_QI_STRANDS_DARK_INK,
        .radius = 3.75f,
        .ribbonWidth = 0.35f,
        .strandCount = 6,
        .swirlSpeed = 1.00f,
        .intensity = 1.00f,
        .seed = 1.10f
    };
    return cfg;
}

VFX_QiStrandsConfig *VFX_QiStrands_GetLiveConfig(void)
{
    if (!s_liveQiStrandsInit) {
        s_liveQiStrandsCfg = VFX_QiStrands_DefaultConfig();
        s_liveQiStrandsInit = true;
    }
    return &s_liveQiStrandsCfg;
}

int VFX_QiStrands_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_QiStrandsConfig *c = (VFX_QiStrandsConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Qi Strands", .type = VFX_PARAM_ENUM,
            .valPtr = &c->variant, .minInt = 0, .maxInt = VFX_QI_STRANDS_VARIANT_COUNT - 1,
            .enumNames = k_qiStrandsNames, .enumCount = VFX_QI_STRANDS_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Qi Strands", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 1.5f, .maxFloat = 14.0f, .stepFloat = 0.25f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Ribbon Width", .group = "Qi Strands", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->ribbonWidth, .minFloat = 0.35f, .maxFloat = 3.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Strands", .group = "Qi Strands", .type = VFX_PARAM_INT,
            .valPtr = &c->strandCount, .minInt = 1, .maxInt = QS_MAX_STRANDS
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl Speed", .group = "Qi Strands", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->swirlSpeed, .minFloat = 0.2f, .maxFloat = 2.8f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Intensity", .group = "Qi Strands", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->intensity, .minFloat = 0.3f, .maxFloat = 2.0f, .stepFloat = 0.1f
        };
    }
    return n;
}

static bool QiStrands_EnsureShader(void)
{
    if (!s_qiStrandsShader.attempted) {
        s_qiStrandsShader.attempted = true;
        s_qiStrandsShader.shader = ResourceManager_LoadShader(
            "core/shaders/qi_strands.vs",
            "core/shaders/qi_strands.fs");
        if (s_qiStrandsShader.shader.id > 0) {
            s_qiStrandsShader.shadowColorLoc = GetShaderLocation(s_qiStrandsShader.shader, "u_shadowColor");
            s_qiStrandsShader.bodyColorLoc   = GetShaderLocation(s_qiStrandsShader.shader, "u_bodyColor");
            s_qiStrandsShader.glowColorLoc   = GetShaderLocation(s_qiStrandsShader.shader, "u_glowColor");
            s_qiStrandsShader.motionLoc      = GetShaderLocation(s_qiStrandsShader.shader, "u_motion");
            s_qiStrandsShader.renderLoc      = GetShaderLocation(s_qiStrandsShader.shader, "u_render");
            s_qiStrandsShader.loaded = true;
        }
    }
    return s_qiStrandsShader.loaded;
}

// Matches HTML buildOrganicVeilGeometry(startAngle, sweepRad, minR, maxR, baseH, maxH, width, seed)
static void QiStrands_DrawSingleVeil(Vector3 center, float radScale, float widthScale,
                                     int strandIdx, float veilScale, float rotYaw)
{
    VC_QiVeilArcDef def = k_qiVeilHtmlDefs[strandIdx % QS_MAX_STRANDS];
    float minR = def.minR * radScale;
    float maxR = def.maxR * radScale;
    float width = def.width * widthScale;

    Vector3 inPts[QS_SEGS + 1];
    Vector3 outPts[QS_SEGS + 1];

    float terrainY[QS_SEGS + 1];
    float gCenter = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    float fallbackY = (gCenter > -1000.0f) ? gCenter : center.y;
    for (int i = 0; i <= QS_SEGS; i += 2) {
        float u = (float)i / (float)QS_SEGS;
        float angle = def.angle + u * def.sweep + sinf(u * 4.5f + def.seed) * 0.14f + rotYaw;
        float rCenter = (minR + (maxR - minR) * powf(u, 0.88f)
                      + (sinf(u * 5.2f + def.seed * 1.7f) * 0.36f + cosf(u * 9.0f - def.seed) * 0.14f) * radScale)
                      * veilScale;
        float gx = center.x + cosf(angle) * rCenter;
        float gz = center.z + sinf(angle) * rCenter;
        float gh = VFX_GroundHeightFromMap(gx, gz, NULL);
        terrainY[i] = (gh > -1000.0f && gh > fallbackY - 2.0f) ? gh : fallbackY;
    }
    for (int i = 1; i < QS_SEGS; i += 2) {
        terrainY[i] = 0.5f * (terrainY[i - 1] + terrainY[i + 1]);
    }

    for (int i = 0; i <= QS_SEGS; i++) {
        float u = (float)i / (float)QS_SEGS;
        float angle = def.angle + u * def.sweep + sinf(u * 4.5f + def.seed) * 0.14f + rotYaw;
        float rCenter = minR + (maxR - minR) * powf(u, 0.88f)
                      + (sinf(u * 5.2f + def.seed * 1.7f) * 0.36f + cosf(u * 9.0f - def.seed) * 0.14f) * radScale;
        rCenter *= veilScale;

        float hCenter = def.baseH + (def.maxH - def.baseH) * sinf(u * PI)
                      + sinf(u * 6.5f + def.seed * 2.1f) * 0.11f;

        float env = sinf(u * PI);
        float halfW = width * (0.35f + 0.65f * powf(fmaxf(env, 0.0f), 0.65f)) * 0.5f * veilScale;
        float tilt = 0.32f + 0.25f * sinf(u * 3.1f + def.seed);

        float cosA = cosf(angle);
        float sinA = sinf(angle);
        float rIn  = fmaxf(0.2f, rCenter - halfW * cosf(tilt));
        float rOut = rCenter + halfW * cosf(tilt);
        float yIn  = terrainY[i] + fmaxf(0.08f, hCenter - halfW * sinf(tilt));
        float yOut = terrainY[i] + fmaxf(0.10f, hCenter + halfW * sinf(tilt));

        inPts[i]  = (Vector3){ center.x + cosA * rIn,  yIn,  center.z + sinA * rIn };
        outPts[i] = (Vector3){ center.x + cosA * rOut, yOut, center.z + sinA * rOut };
    }

    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 255, 255, 255);
    rlNormal3f(0.0f, 1.0f, 0.0f);
    for (int i = 0; i < QS_SEGS; i++) {
        float u0 = (float)i / (float)QS_SEGS;
        float u1 = (float)(i + 1) / (float)QS_SEGS;

        Vector3 a = inPts[i], b = outPts[i], c = inPts[i + 1], d = outPts[i + 1];

        rlTexCoord2f(u0, 0.0f); rlVertex3f(a.x, a.y, a.z);
        rlTexCoord2f(u0, 1.0f); rlVertex3f(b.x, b.y, b.z);
        rlTexCoord2f(u1, 0.0f); rlVertex3f(c.x, c.y, c.z);

        rlTexCoord2f(u0, 1.0f); rlVertex3f(b.x, b.y, b.z);
        rlTexCoord2f(u1, 1.0f); rlVertex3f(d.x, d.y, d.z);
        rlTexCoord2f(u1, 0.0f); rlVertex3f(c.x, c.y, c.z);
    }
    rlEnd();
}

void VFX_ComposeQiStrandsEx(Vector3 center, float t01, const VFX_QiStrandsConfig *cfgPtr)
{
    VFX_QiStrandsConfig cfg = cfgPtr ? *cfgPtr : VFX_QiStrands_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if ((int)cfg.variant < 0 || cfg.variant >= VFX_QI_STRANDS_VARIANT_COUNT)
        cfg.variant = VFX_QI_STRANDS_WHITE_SUMIE;
    if (cfg.strandCount < 1) cfg.strandCount = 1;
    if (cfg.strandCount > QS_MAX_STRANDS) cfg.strandCount = QS_MAX_STRANDS;
    if (cfg.radius < 0.5f) cfg.radius = 0.5f;
    if (cfg.ribbonWidth < 0.1f) cfg.ribbonWidth = 0.1f;

    VC_QiStrandsStyle st = k_qiStrandsStyles[cfg.variant];
    float ageSec = t01 * 2.8f * (cfg.swirlSpeed > 0.05f ? cfg.swirlSpeed : 1.0f);
    float veilScale = 0.68f + (1.08f - 0.68f) * powf(t01, 0.52f);
    float rotYaw = ageSec * 0.14f * cfg.swirlSpeed;
    float radScale = cfg.radius / 8.0f;
    float widthScale = cfg.ribbonWidth / 1.55f;
    bool hasShader = QiStrands_EnsureShader();

    for (int pass = 0; pass < 2; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_qiStrandsShader.shader);
            float shadow[3] = { st.shadowColor.x, st.shadowColor.y, st.shadowColor.z };
            float body[3]   = { st.bodyColor.x,   st.bodyColor.y,   st.bodyColor.z };
            float glow[3]   = { st.glowColor.x,   st.glowColor.y,   st.glowColor.z };
            if (s_qiStrandsShader.shadowColorLoc >= 0) SetShaderValue(s_qiStrandsShader.shader, s_qiStrandsShader.shadowColorLoc, shadow, SHADER_UNIFORM_VEC3);
            if (s_qiStrandsShader.bodyColorLoc >= 0)   SetShaderValue(s_qiStrandsShader.shader, s_qiStrandsShader.bodyColorLoc, body, SHADER_UNIFORM_VEC3);
            if (s_qiStrandsShader.glowColorLoc >= 0)   SetShaderValue(s_qiStrandsShader.shader, s_qiStrandsShader.glowColorLoc, glow, SHADER_UNIFORM_VEC3);

            for (int s = 0; s < cfg.strandCount; s++) {
                float motion[4] = { t01, ageSec, cfg.swirlSpeed, st.waveAmp };
                float render[4] = { cfg.intensity, st.emissionGain * cfg.intensity, (pass == 0) ? 0.0f : 1.0f, cfg.seed + k_qiVeilHtmlDefs[s].seed };
                if (s_qiStrandsShader.motionLoc >= 0) SetShaderValue(s_qiStrandsShader.shader, s_qiStrandsShader.motionLoc, motion, SHADER_UNIFORM_VEC4);
                if (s_qiStrandsShader.renderLoc >= 0) SetShaderValue(s_qiStrandsShader.shader, s_qiStrandsShader.renderLoc, render, SHADER_UNIFORM_VEC4);

                QiStrands_DrawSingleVeil(center, radScale, widthScale, s, veilScale, rotYaw);
                rlDrawRenderBatchActive();
            }
            SkillManager_EndShader();
        } else {
            for (int s = 0; s < cfg.strandCount; s++) {
                QiStrands_DrawSingleVeil(center, radScale, widthScale, s, veilScale, rotYaw);
            }
            rlDrawRenderBatchActive();
        }

        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeQiStrands(Vector3 center, float radius, int strandCount, float t01, VFX_QiStrandsVariant variant)
{
    VFX_QiStrandsConfig cfg = VFX_QiStrands_DefaultConfig();
    cfg.variant = variant;
    cfg.radius = radius > 0.2f ? radius : 8.0f;
    if (strandCount > 0) cfg.strandCount = strandCount;
    VFX_ComposeQiStrandsEx(center, t01, &cfg);
}

int VFX_QiStrands_SpawnEx(Vector3 center, const VFX_QiStrandsConfig *cfg, float duration)
{
    int slot = -1;
    for (int i = 0; i < QS_MAX_INST; i++) {
        if (!s_qiStrands[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    s_qiStrands[slot].active = true;
    s_qiStrands[slot].center = center;
    s_qiStrands[slot].cfg = cfg ? *cfg : VFX_QiStrands_DefaultConfig();
    s_qiStrands[slot].elapsed = 0.0f;
    s_qiStrands[slot].duration = (duration > 0.05f) ? duration : 2.6f;
    return slot;
}

int VFX_QiStrands_Spawn(Vector3 center, float radius, float duration, VFX_QiStrandsVariant variant)
{
    VFX_QiStrandsConfig cfg = VFX_QiStrands_DefaultConfig();
    cfg.variant = variant;
    cfg.radius = radius > 0.2f ? radius : 8.0f;
    return VFX_QiStrands_SpawnEx(center, &cfg, duration);
}

void VFX_QiStrands_Kill(int handle)
{
    if (handle >= 0 && handle < QS_MAX_INST) s_qiStrands[handle].active = false;
}

void VC_QiStrands_Update(float dt)
{
    for (int i = 0; i < QS_MAX_INST; i++) {
        if (!s_qiStrands[i].active) continue;
        s_qiStrands[i].elapsed += dt;
        if (s_qiStrands[i].elapsed >= s_qiStrands[i].duration) {
            s_qiStrands[i].active = false;
        }
    }
}

void VC_QiStrands_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < QS_MAX_INST; i++) {
        if (!s_qiStrands[i].active) continue;
        float t01 = s_qiStrands[i].elapsed / s_qiStrands[i].duration;
        VFX_ComposeQiStrandsEx(s_qiStrands[i].center, t01, &s_qiStrands[i].cfg);
    }
}
