// ── Common Primary: 3D Cupped Martial Palm Seal (VFX_PalmSeal) ───────────────
// Sculpted cambered 3D dome-disc (or terrain-conforming ground stamp) rendering
// an analytic five-fingered martial palm SDF with dual-pass BODY (dark ink
// carrier for bright-background contrast) + EMISSION (bioluminescent Lao Gong
// core & five-finger meridian veins). Material-driven via VC_MaterialId.

#define PALM_SEAL_MAX          12
#define PALM_SEAL_SLICES       36
#define PALM_SEAL_RINGS        10
#define PALM_SEAL_SAMPLE_RINGS 4
#define PALM_SEAL_SAMPLES      16

typedef struct {
    bool active;
    Vector3 pos;
    Vector3 forward;
    VFX_PalmSealConfig cfg;
    float elapsed;
    float duration;
} VC_PalmSealInst;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int glowColorLoc;
    int motionLoc;
    int paramsLoc;
    int renderLoc;
    bool attempted;
    bool loaded;
} VC_PalmSealShader;

static VC_PalmSealInst s_palmSeals[PALM_SEAL_MAX] = {0};
static VC_PalmSealShader s_palmSealShader = {0};
static VFX_PalmSealConfig s_livePalmSealCfg;
static bool s_livePalmSealInit = false;

static const char *const k_palmSealModeNames[VFX_PALM_SEAL_MODE_COUNT] = {
    "PROJECTILE THRUST",
    "IMPACT STAMP"
};

static const char *const k_palmSealMatNames[VC_MAT_COUNT] = {
    [VC_MAT_FIRE] = "FIRE", [VC_MAT_ICE] = "ICE", [VC_MAT_WATER] = "WATER",
    [VC_MAT_LIGHTNING] = "LIGHTNING", [VC_MAT_EARTH] = "EARTH", [VC_MAT_WOOD] = "WOOD",
    [VC_MAT_METAL] = "METAL", [VC_MAT_TAIJI] = "TAIJI", [VC_MAT_HOLY] = "HOLY",
    [VC_MAT_VOID] = "VOID", [VC_MAT_POISON] = "POISON", [VC_MAT_QI] = "QI"
};

static float PalmSeal_Smoothstep(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static bool PalmSeal_EnsureShader(void)
{
    if (s_palmSealShader.attempted) return s_palmSealShader.loaded;
    s_palmSealShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/palm_seal.vs", "core/shaders/palm_seal.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_palmSealShader.shader = sh;
    s_palmSealShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_palmSealShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_palmSealShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_palmSealShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_palmSealShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_palmSealShader.renderLoc      = GetShaderLocation(sh, "u_render");
    s_palmSealShader.loaded = true;
    return true;
}

static float PalmSeal_SampleTerrainY(const float gridH[PALM_SEAL_SAMPLE_RINGS + 1][PALM_SEAL_SAMPLES],
                                     float rNorm, float angle01)
{
    float rf = rNorm * (float)PALM_SEAL_SAMPLE_RINGS;
    int r0 = (int)rf;
    if (r0 < 0) r0 = 0;
    if (r0 >= PALM_SEAL_SAMPLE_RINGS) r0 = PALM_SEAL_SAMPLE_RINGS - 1;
    int r1 = r0 + 1;
    float rFrac = rf - (float)r0;

    float af = angle01 * (float)PALM_SEAL_SAMPLES;
    int a0 = ((int)af) % PALM_SEAL_SAMPLES;
    if (a0 < 0) a0 += PALM_SEAL_SAMPLES;
    int a1 = (a0 + 1) % PALM_SEAL_SAMPLES;
    float aFrac = af - floorf(af);

    float h0 = gridH[r0][a0] + (gridH[r0][a1] - gridH[r0][a0]) * aFrac;
    float h1 = gridH[r1][a0] + (gridH[r1][a1] - gridH[r1][a0]) * aFrac;
    return h0 + (h1 - h0) * rFrac;
}

const char *VFX_PalmSealMode_Name(VFX_PalmSealMode mode)
{
    if ((unsigned int)mode >= VFX_PALM_SEAL_MODE_COUNT) return k_palmSealModeNames[0];
    return k_palmSealModeNames[mode];
}

VFX_PalmSealConfig VFX_PalmSeal_DefaultConfig(void)
{
    return (VFX_PalmSealConfig){
        .mode = VFX_PALM_SEAL_PROJECTILE,
        .material = VC_MAT_POISON,
        .radius = 1.05f,
        .cupDepth = 0.26f,
        .density = 1.15f,
        .emissionGain = 2.65f,
        .spinSpeed = 0.0f,
        .rimWeight = 1.00f,
        .pitchTiltDeg = 0.0f,
        .heading = { 0.0f, 0.0f, 0.0f },
        .mirrorX = false,
        .seed = 3.17f
    };
}

VFX_PalmSealConfig *VFX_PalmSeal_GetLiveConfig(void)
{
    if (!s_livePalmSealInit) {
        s_livePalmSealCfg = VFX_PalmSeal_DefaultConfig();
        s_livePalmSealInit = true;
    }
    return &s_livePalmSealCfg;
}

int VFX_PalmSeal_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_PalmSealConfig *c = (VFX_PalmSealConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Mode", .group = "Palm Seal", .type = VFX_PARAM_ENUM,
            .valPtr = &c->mode, .minInt = 0, .maxInt = VFX_PALM_SEAL_MODE_COUNT - 1,
            .enumNames = k_palmSealModeNames, .enumCount = VFX_PALM_SEAL_MODE_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Element", .group = "Palm Seal", .type = VFX_PARAM_ENUM,
            .valPtr = &c->material, .minInt = 0, .maxInt = VC_MAT_COUNT - 1,
            .enumNames = k_palmSealMatNames, .enumCount = VC_MAT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.35f, .maxFloat = 2.8f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Cup Depth", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->cupDepth, .minFloat = 0.0f, .maxFloat = 0.65f, .stepFloat = 0.02f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Density", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->density, .minFloat = 0.25f, .maxFloat = 2.0f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Emission", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->emissionGain, .minFloat = 0.0f, .maxFloat = 4.5f, .stepFloat = 0.1f
        };
    }
    return n;
}

static void PalmSeal_ResolvePalette(VC_MaterialId matId, Vector3 *outShadow,
                                    Vector3 *outBody, Vector3 *outGlow)
{
    if (matId == VC_MAT_POISON) {
        // Unified Five-Venom Độc Mặc & Bích Cổ palette (high bright-bg darken%)
        *outShadow = (Vector3){ 0.022f, 0.068f, 0.044f };
        *outBody   = (Vector3){ 0.110f, 0.465f, 0.190f };
        *outGlow   = (Vector3){ 0.500f, 1.000f, 0.380f };
        return;
    }
    if (matId == VC_MAT_FIRE) {
        // Xích Dương Lưu Tinh palette: charred-obsidian soot carrier (bright-bg darken%),
        // vermilion-crimson body, incandescent solar-gold Lao Gong core
        *outShadow = (Vector3){ 0.055f, 0.016f, 0.014f };
        *outBody   = (Vector3){ 0.880f, 0.240f, 0.080f };
        *outGlow   = (Vector3){ 1.000f, 0.840f, 0.420f };
        return;
    }
    const VFX_ElementMaterial *m = VFX_Material(matId);
    Vector4 b = ColorNormalize(m->body);
    Vector4 g = ColorNormalize(m->glow);
    *outShadow = (Vector3){ b.x * 0.24f, b.y * 0.24f, b.z * 0.24f };
    *outBody   = (Vector3){ b.x * 0.88f, b.y * 0.88f, b.z * 0.88f };
    *outGlow   = (Vector3){ g.x, g.y, g.z };
}

void VFX_ComposePalmSealEx(Vector3 pos, Vector3 forwardOrNormal, float t01,
                           const VFX_PalmSealConfig *cfgPtr)
{
    VFX_PalmSealConfig cfg = cfgPtr ? *cfgPtr : VFX_PalmSeal_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if (cfg.radius < 0.25f) cfg.radius = 0.25f;

    Vector3 fwd = (Vector3LengthSqr(forwardOrNormal) > 1e-6f)
        ? Vector3Normalize(forwardOrNormal)
        : (Vector3){ 0.0f, 0.0f, 1.0f };
    // Terrain-conforming ground stamp ONLY for STAMP mode with near-vertical normal
    // (never for a steep downward khinh cong PROJECTILE flight!)
    bool groundStamp = (cfg.mode == VFX_PALM_SEAL_STAMP) && (fabsf(fwd.y) > 0.72f);
    if (groundStamp && fwd.y < 0.0f) fwd = Vector3Negate(fwd);

    bool isStamp = (cfg.mode == VFX_PALM_SEAL_STAMP) || groundStamp;
    float scaleCurve = isStamp
        ? (0.72f + 0.34f * PalmSeal_Smoothstep(0.0f, 0.18f, t01))
        : (0.45f + 0.55f * PalmSeal_Smoothstep(0.0f, 0.18f, t01));
    float meshR = cfg.radius * scaleCurve;
    float ageSec = t01 * 1.45f;
    float spinRad = isStamp ? 0.0f : (cfg.spinSpeed * ageSec);
    float erode01 = PalmSeal_Smoothstep(isStamp ? 0.52f : 0.68f, 1.0f, t01);

    Vector3 rightAxis, upAxis, planeNormal = fwd;
    float gridH[PALM_SEAL_SAMPLE_RINGS + 1][PALM_SEAL_SAMPLES];
    if (groundStamp) {
        Vector3 flatH = { cfg.heading.x, 0.0f, cfg.heading.z };
        upAxis = (Vector3LengthSqr(flatH) > 1e-6f)
            ? Vector3Normalize(flatH)
            : (Vector3){ 0.0f, 0.0f, 1.0f };
        rightAxis = Vector3Normalize(Vector3CrossProduct(upAxis, (Vector3){ 0.0f, 1.0f, 0.0f }));
        float g0 = VFX_GroundHeightFromMap(pos.x, pos.z, NULL);
        float baseY = (g0 > -1000.0f ? g0 : pos.y) + 0.065f;
        for (int s = 0; s < PALM_SEAL_SAMPLES; s++) gridH[0][s] = baseY;
        for (int ri = 1; ri <= PALM_SEAL_SAMPLE_RINGS; ri++) {
            float rr = meshR * ((float)ri / (float)PALM_SEAL_SAMPLE_RINGS);
            for (int s = 0; s < PALM_SEAL_SAMPLES; s++) {
                float a = ((float)s / (float)PALM_SEAL_SAMPLES) * (2.0f * PI);
                Vector3 samplePt = Vector3Add(pos, Vector3Add(Vector3Scale(rightAxis, cosf(a) * rr),
                                                              Vector3Scale(upAxis,    sinf(a) * rr)));
                float gh = VFX_GroundHeightFromMap(samplePt.x, samplePt.z, NULL);
                gridH[ri][s] = (gh > -1000.0f && gh > baseY - 2.0f) ? (gh + 0.065f) : baseY;
            }
        }
    } else {
        // Singularity-free 3D right-hand basis strictly perpendicular to full 3D fwd
        // across [-90..+90] deg pitch (handles horizontal shots AND steep khinh cong dives!).
        Vector3 worldUp = (Vector3){ 0.0f, 1.0f, 0.0f };
        Vector3 refFlat = { cfg.heading.x, 0.0f, cfg.heading.z };
        if (Vector3LengthSqr(refFlat) < 1e-6f) {
            refFlat = (Vector3){ fwd.x, 0.0f, fwd.z };
        }
        refFlat = (Vector3LengthSqr(refFlat) > 1e-6f)
            ? Vector3Normalize(refFlat)
            : (Vector3){ 0.0f, 0.0f, 1.0f };
        rightAxis = Vector3Normalize(Vector3CrossProduct(refFlat, worldUp));

        planeNormal = fwd;
        if (fabsf(cfg.pitchTiltDeg) > 0.5f) {
            float tiltRad = Clamp(cfg.pitchTiltDeg, -75.0f, 75.0f) * DEG2RAD;
            Vector3 upPerp = Vector3Normalize(Vector3CrossProduct(rightAxis, planeNormal));
            planeNormal = Vector3Normalize(Vector3Add(Vector3Scale(planeNormal, cosf(tiltRad)),
                                                      Vector3Scale(upPerp, sinf(tiltRad))));
        }
        upAxis = Vector3Normalize(Vector3CrossProduct(rightAxis, planeNormal));
        rightAxis = Vector3Normalize(Vector3CrossProduct(planeNormal, upAxis));
    }

    Vector3 shadowCol, bodyCol, glowCol;
    PalmSeal_ResolvePalette(cfg.material, &shadowCol, &bodyCol, &glowCol);

    bool hasShader = PalmSeal_EnsureShader();
    int passCount = (hasShader && cfg.emissionGain > 0.001f) ? 2 : 1;
    float cupM = groundStamp ? 0.0f : (cfg.cupDepth * meshR);

    for (int pass = 0; pass < passCount; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_palmSealShader.shader);
            float sh[3] = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3] = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3] = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, spinRad, isStamp ? 1.0f : 0.0f };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, erode01 };
            float rnd[4] = { (float)pass, cfg.mirrorX ? 1.0f : 0.0f, cfg.rimWeight, 0.0f };
            if (s_palmSealShader.shadowColorLoc >= 0) SetShaderValue(s_palmSealShader.shader, s_palmSealShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_palmSealShader.bodyColorLoc >= 0)   SetShaderValue(s_palmSealShader.shader, s_palmSealShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_palmSealShader.glowColorLoc >= 0)   SetShaderValue(s_palmSealShader.shader, s_palmSealShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_palmSealShader.motionLoc >= 0)      SetShaderValue(s_palmSealShader.shader, s_palmSealShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_palmSealShader.paramsLoc >= 0)      SetShaderValue(s_palmSealShader.shader, s_palmSealShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
            if (s_palmSealShader.renderLoc >= 0)      SetShaderValue(s_palmSealShader.shader, s_palmSealShader.renderLoc,      rnd, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(planeNormal.x, planeNormal.y, planeNormal.z);

        for (int ri = 0; ri < PALM_SEAL_RINGS; ri++) {
            float r0n = (float)ri / (float)PALM_SEAL_RINGS;
            float r1n = (float)(ri + 1) / (float)PALM_SEAL_RINGS;
            float r0 = r0n * meshR;
            float r1 = r1n * meshR;
            float z0 = (1.0f - r0n * r0n) * cupM;
            float z1 = (1.0f - r1n * r1n) * cupM;

            for (int s = 0; s < PALM_SEAL_SLICES; s++) {
                float u0 = (float)s / (float)PALM_SEAL_SLICES;
                float u1 = (float)(s + 1) / (float)PALM_SEAL_SLICES;
                float a0 = u0 * (2.0f * PI);
                float a1 = u1 * (2.0f * PI);
                float c0 = cosf(a0), s0 = sinf(a0);
                float c1 = cosf(a1), s1 = sinf(a1);

                Vector3 p00, p01, p10, p11;
                if (groundStamp) {
                    Vector3 g00 = Vector3Add(pos, Vector3Add(Vector3Scale(rightAxis, c0 * r0), Vector3Scale(upAxis, s0 * r0)));
                    Vector3 g01 = Vector3Add(pos, Vector3Add(Vector3Scale(rightAxis, c1 * r0), Vector3Scale(upAxis, s1 * r0)));
                    Vector3 g10 = Vector3Add(pos, Vector3Add(Vector3Scale(rightAxis, c0 * r1), Vector3Scale(upAxis, s0 * r1)));
                    Vector3 g11 = Vector3Add(pos, Vector3Add(Vector3Scale(rightAxis, c1 * r1), Vector3Scale(upAxis, s1 * r1)));
                    p00 = (Vector3){ g00.x, PalmSeal_SampleTerrainY(gridH, r0n, u0), g00.z };
                    p01 = (Vector3){ g01.x, PalmSeal_SampleTerrainY(gridH, r0n, u1), g01.z };
                    p10 = (Vector3){ g10.x, PalmSeal_SampleTerrainY(gridH, r1n, u0), g10.z };
                    p11 = (Vector3){ g11.x, PalmSeal_SampleTerrainY(gridH, r1n, u1), g11.z };
                } else {
                    Vector3 f0 = Vector3Scale(planeNormal, z0);
                    Vector3 f1 = Vector3Scale(planeNormal, z1);
                    p00 = Vector3Add(Vector3Add(pos, f0), Vector3Add(Vector3Scale(rightAxis, c0 * r0), Vector3Scale(upAxis, s0 * r0)));
                    p01 = Vector3Add(Vector3Add(pos, f0), Vector3Add(Vector3Scale(rightAxis, c1 * r0), Vector3Scale(upAxis, s1 * r0)));
                    p10 = Vector3Add(Vector3Add(pos, f1), Vector3Add(Vector3Scale(rightAxis, c0 * r1), Vector3Scale(upAxis, s0 * r1)));
                    p11 = Vector3Add(Vector3Add(pos, f1), Vector3Add(Vector3Scale(rightAxis, c1 * r1), Vector3Scale(upAxis, s1 * r1)));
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

void VFX_ComposePalmSeal(Vector3 pos, Vector3 forwardOrNormal, VC_MaterialId mat,
                         float radius, float t01)
{
    VFX_PalmSealConfig cfg = VFX_PalmSeal_DefaultConfig();
    cfg.material = mat;
    cfg.radius = radius;
    VFX_ComposePalmSealEx(pos, forwardOrNormal, t01, &cfg);
}

int VFX_PalmSeal_SpawnEx(Vector3 pos, Vector3 forwardOrNormal,
                         const VFX_PalmSealConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < PALM_SEAL_MAX; i++) {
        if (!s_palmSeals[i].active) { slot = i; break; }
        float t = s_palmSeals[i].duration > 0.0f ? (s_palmSeals[i].elapsed / s_palmSeals[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    s_palmSeals[slot].active = true;
    s_palmSeals[slot].pos = pos;
    s_palmSeals[slot].forward = (Vector3LengthSqr(forwardOrNormal) > 1e-6f)
        ? Vector3Normalize(forwardOrNormal) : (Vector3){ 0.0f, 0.0f, 1.0f };
    s_palmSeals[slot].cfg = cfgPtr ? *cfgPtr : VFX_PalmSeal_DefaultConfig();
    s_palmSeals[slot].elapsed = 0.0f;
    s_palmSeals[slot].duration = duration > 0.05f ? duration : 0.45f;
    return slot;
}

void VFX_PalmSeal_Kill(int handle)
{
    if (handle >= 0 && handle < PALM_SEAL_MAX) s_palmSeals[handle].active = false;
}

static void VC_PalmSeal_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < PALM_SEAL_MAX; i++) {
        if (!s_palmSeals[i].active) continue;
        s_palmSeals[i].elapsed += dt;
        if (s_palmSeals[i].elapsed >= s_palmSeals[i].duration) {
            s_palmSeals[i].active = false;
        }
    }
}

static void VC_PalmSeal_Draw3D(Camera3D camera)
{
    (void)camera;
    for (int i = 0; i < PALM_SEAL_MAX; i++) {
        if (!s_palmSeals[i].active) continue;
        float t01 = s_palmSeals[i].duration > 0.0f
            ? (s_palmSeals[i].elapsed / s_palmSeals[i].duration) : 1.0f;
        VFX_ComposePalmSealEx(s_palmSeals[i].pos, s_palmSeals[i].forward, t01, &s_palmSeals[i].cfg);
    }
}
