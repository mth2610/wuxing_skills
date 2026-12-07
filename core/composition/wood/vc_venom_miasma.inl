// ── Wood Primary: Terrain-Conforming Venom Miasma & Telegraph Pool ──────────
// Dual-pass (BODY + EMISSION) low-altitude ground shader (y <= 0.24m, C11 safe)
// supporting 3 modes:
//   0. TELEGRAPH  — C9 physical creeping venom web + accelerating boiling rim
//   1. POOL       — C11 hollow-center corrosive mire with popping venom blisters
//   2. SANCTUARY  — C11 purified celadon-jade ring with tick-synced pulse wave

#define VENOM_MIASMA_MAX          8
#define VENOM_MIASMA_SLICES       56
#define VENOM_MIASMA_RINGS        10
#define VENOM_MIASMA_SAMPLE_RINGS 4
#define VENOM_MIASMA_SAMPLES      16

typedef struct {
    bool active;
    Vector3 center;
    VFX_VenomMiasmaConfig cfg;
    float elapsed;
    float duration;
    float pulse01;
} VC_VenomMiasmaInst;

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
} VC_VenomMiasmaShader;

static VC_VenomMiasmaInst s_venomMiasmas[VENOM_MIASMA_MAX] = {0};
static VC_VenomMiasmaShader s_venomMiasmaShader = {0};
static VFX_VenomMiasmaConfig s_liveVenomMiasmaCfg;
static bool s_liveVenomMiasmaInit = false;

static const char *const k_venomMiasmaModeNames[VFX_VENOM_MIASMA_MODE_COUNT] = {
    "TELEGRAPH SEEPAGE",
    "CORROSIVE POOL",
    "PURIFIED SANCTUARY"
};

static bool VenomMiasma_EnsureShader(void)
{
    if (s_venomMiasmaShader.attempted) return s_venomMiasmaShader.loaded;
    s_venomMiasmaShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/venom_miasma.vs", "core/shaders/venom_miasma.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_venomMiasmaShader.shader = sh;
    s_venomMiasmaShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_venomMiasmaShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_venomMiasmaShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_venomMiasmaShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_venomMiasmaShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_venomMiasmaShader.renderLoc      = GetShaderLocation(sh, "u_render");
    s_venomMiasmaShader.loaded = true;
    return true;
}

static float VenomMiasma_SampleTerrainY(const float gridH[VENOM_MIASMA_SAMPLE_RINGS + 1][VENOM_MIASMA_SAMPLES],
                                        float rNorm, float angle01)
{
    float rf = rNorm * (float)VENOM_MIASMA_SAMPLE_RINGS;
    int r0 = (int)rf;
    if (r0 < 0) r0 = 0;
    if (r0 >= VENOM_MIASMA_SAMPLE_RINGS) r0 = VENOM_MIASMA_SAMPLE_RINGS - 1;
    int r1 = r0 + 1;
    float rFrac = rf - (float)r0;

    float af = angle01 * (float)VENOM_MIASMA_SAMPLES;
    int a0 = ((int)af) % VENOM_MIASMA_SAMPLES;
    if (a0 < 0) a0 += VENOM_MIASMA_SAMPLES;
    int a1 = (a0 + 1) % VENOM_MIASMA_SAMPLES;
    float aFrac = af - floorf(af);

    float h0 = gridH[r0][a0] + (gridH[r0][a1] - gridH[r0][a0]) * aFrac;
    float h1 = gridH[r1][a0] + (gridH[r1][a1] - gridH[r1][a0]) * aFrac;
    return h0 + (h1 - h0) * rFrac;
}

const char *VFX_VenomMiasmaMode_Name(VFX_VenomMiasmaMode mode)
{
    if ((unsigned int)mode >= VFX_VENOM_MIASMA_MODE_COUNT) return k_venomMiasmaModeNames[0];
    return k_venomMiasmaModeNames[mode];
}

VFX_VenomMiasmaConfig VFX_VenomMiasma_DefaultConfig(void)
{
    return (VFX_VenomMiasmaConfig){
        .mode = VFX_VENOM_MIASMA_POOL,
        .radius = 2.85f,
        .density = 1.05f,
        .emissionGain = 2.15f,
        .boilRate = 1.15f,
        .maxAlpha = 0.34f,
        .seed = 2.41f
    };
}

VFX_VenomMiasmaConfig *VFX_VenomMiasma_GetLiveConfig(void)
{
    if (!s_liveVenomMiasmaInit) {
        s_liveVenomMiasmaCfg = VFX_VenomMiasma_DefaultConfig();
        s_liveVenomMiasmaInit = true;
    }
    return &s_liveVenomMiasmaCfg;
}

int VFX_VenomMiasma_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_VenomMiasmaConfig *c = (VFX_VenomMiasmaConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Mode", .group = "Venom Miasma", .type = VFX_PARAM_ENUM,
            .valPtr = &c->mode, .minInt = 0, .maxInt = VFX_VENOM_MIASMA_MODE_COUNT - 1,
            .enumNames = k_venomMiasmaModeNames, .enumCount = VFX_VENOM_MIASMA_MODE_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.8f, .maxFloat = 6.0f, .stepFloat = 0.1f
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
            .valPtr = &c->emissionGain, .minFloat = 0.0f, .maxFloat = 4.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Boil Rate", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->boilRate, .minFloat = 0.25f, .maxFloat = 3.0f, .stepFloat = 0.1f
        };
    }
    return n;
}

static void VenomMiasma_DrawInternal(Vector3 center, float t01, float ageSec,
                                     float pulse01, const VFX_VenomMiasmaConfig *cfgPtr)
{
    VFX_VenomMiasmaConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomMiasma_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if (cfg.radius < 0.45f) cfg.radius = 0.45f;
    if ((unsigned int)cfg.mode >= VFX_VENOM_MIASMA_MODE_COUNT) cfg.mode = VFX_VENOM_MIASMA_POOL;

    // Unified palette: abyssal obsidian-jade for hostile telegraph/pool;
    // purified celadon-jade for Slot 7 sanctuary support
    Vector3 shadowCol, bodyCol, glowCol;
    float alphaCap = cfg.maxAlpha > 0.05f ? cfg.maxAlpha : 0.34f;
    if (cfg.mode == VFX_VENOM_MIASMA_SANCTUARY) {
        shadowCol = (Vector3){ 0.032f, 0.145f, 0.118f };
        bodyCol   = (Vector3){ 0.125f, 0.490f, 0.395f };
        glowCol   = (Vector3){ 0.450f, 0.960f, 0.740f };
        if (alphaCap > 0.30f) alphaCap = 0.30f;
    } else if (cfg.mode == VFX_VENOM_MIASMA_TELEGRAPH) {
        shadowCol = (Vector3){ 0.020f, 0.064f, 0.040f };
        bodyCol   = (Vector3){ 0.115f, 0.475f, 0.195f };
        glowCol   = (Vector3){ 0.560f, 1.000f, 0.400f };
        if (alphaCap < 0.48f) alphaCap = 0.54f; // Crisp telegraph contrast on bright snow
    } else {
        shadowCol = (Vector3){ 0.018f, 0.058f, 0.038f };
        bodyCol   = (Vector3){ 0.105f, 0.440f, 0.180f };
        glowCol   = (Vector3){ 0.500f, 1.000f, 0.380f };
        if (alphaCap > 0.35f) alphaCap = 0.35f; // Strictly C11 ground-layer compliant
    }

    float gridH[VENOM_MIASMA_SAMPLE_RINGS + 1][VENOM_MIASMA_SAMPLES];
    float g0 = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    float baseY = (g0 > -1000.0f ? g0 : center.y) + 0.055f;
    for (int s = 0; s < VENOM_MIASMA_SAMPLES; s++) gridH[0][s] = baseY;
    for (int ri = 1; ri <= VENOM_MIASMA_SAMPLE_RINGS; ri++) {
        float rr = cfg.radius * ((float)ri / (float)VENOM_MIASMA_SAMPLE_RINGS);
        for (int s = 0; s < VENOM_MIASMA_SAMPLES; s++) {
            float a = ((float)s / (float)VENOM_MIASMA_SAMPLES) * (2.0f * PI);
            float gh = VFX_GroundHeightFromMap(center.x + cosf(a) * rr, center.z + sinf(a) * rr, NULL);
            gridH[ri][s] = (gh > -1000.0f && gh > baseY - 2.0f) ? (gh + 0.055f) : baseY;
        }
    }

    bool hasShader = VenomMiasma_EnsureShader();
    int passCount = (hasShader && cfg.emissionGain > 0.001f) ? 2 : 1;

    for (int pass = 0; pass < passCount; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_venomMiasmaShader.shader);
            float sh[3] = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3] = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3] = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, cfg.radius, (float)cfg.mode };
            float prm[4] = { cfg.density, cfg.emissionGain, pulse01, cfg.seed };
            float rnd[4] = { (float)pass, alphaCap, cfg.boilRate, 0.0f };
            if (s_venomMiasmaShader.shadowColorLoc >= 0) SetShaderValue(s_venomMiasmaShader.shader, s_venomMiasmaShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_venomMiasmaShader.bodyColorLoc >= 0)   SetShaderValue(s_venomMiasmaShader.shader, s_venomMiasmaShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_venomMiasmaShader.glowColorLoc >= 0)   SetShaderValue(s_venomMiasmaShader.shader, s_venomMiasmaShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_venomMiasmaShader.motionLoc >= 0)      SetShaderValue(s_venomMiasmaShader.shader, s_venomMiasmaShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_venomMiasmaShader.paramsLoc >= 0)      SetShaderValue(s_venomMiasmaShader.shader, s_venomMiasmaShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
            if (s_venomMiasmaShader.renderLoc >= 0)      SetShaderValue(s_venomMiasmaShader.shader, s_venomMiasmaShader.renderLoc,      rnd, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(0.0f, 1.0f, 0.0f);

        for (int ri = 0; ri < VENOM_MIASMA_RINGS; ri++) {
            float r0n = (float)ri / (float)VENOM_MIASMA_RINGS;
            float r1n = (float)(ri + 1) / (float)VENOM_MIASMA_RINGS;
            float r0 = r0n * cfg.radius;
            float r1 = r1n * cfg.radius;
            // Subtle 0.08m edge lip strictly under C11 y <= 0.30m ceiling
            float lip0 = 0.08f * r0n * r0n * (1.0f - r0n);
            float lip1 = 0.08f * r1n * r1n * (1.0f - r1n);

            for (int s = 0; s < VENOM_MIASMA_SLICES; s++) {
                float u0 = (float)s / (float)VENOM_MIASMA_SLICES;
                float u1 = (float)(s + 1) / (float)VENOM_MIASMA_SLICES;
                float a0 = u0 * (2.0f * PI);
                float a1 = u1 * (2.0f * PI);
                float c0 = cosf(a0), s0 = sinf(a0);
                float c1 = cosf(a1), s1 = sinf(a1);

                Vector3 p00 = { center.x + c0 * r0, VenomMiasma_SampleTerrainY(gridH, r0n, u0) + lip0, center.z + s0 * r0 };
                Vector3 p01 = { center.x + c1 * r0, VenomMiasma_SampleTerrainY(gridH, r0n, u1) + lip0, center.z + s1 * r0 };
                Vector3 p10 = { center.x + c0 * r1, VenomMiasma_SampleTerrainY(gridH, r1n, u0) + lip1, center.z + s0 * r1 };
                Vector3 p11 = { center.x + c1 * r1, VenomMiasma_SampleTerrainY(gridH, r1n, u1) + lip1, center.z + s1 * r1 };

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

void VFX_ComposeVenomMiasmaEx(Vector3 center, float t01, const VFX_VenomMiasmaConfig *cfgPtr)
{
    VenomMiasma_DrawInternal(center, t01, t01 * 2.5f, 0.0f, cfgPtr);
}

void VFX_ComposeVenomMiasma(Vector3 center, float radius, float t01, VFX_VenomMiasmaMode mode)
{
    VFX_VenomMiasmaConfig cfg = VFX_VenomMiasma_DefaultConfig();
    cfg.radius = radius;
    cfg.mode = mode;
    VFX_ComposeVenomMiasmaEx(center, t01, &cfg);
}

int VFX_VenomMiasma_SpawnEx(Vector3 center, const VFX_VenomMiasmaConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < VENOM_MIASMA_MAX; i++) {
        if (!s_venomMiasmas[i].active) { slot = i; break; }
        float t = s_venomMiasmas[i].duration > 0.0f ? (s_venomMiasmas[i].elapsed / s_venomMiasmas[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    s_venomMiasmas[slot].active = true;
    s_venomMiasmas[slot].center = center;
    s_venomMiasmas[slot].cfg = cfgPtr ? *cfgPtr : VFX_VenomMiasma_DefaultConfig();
    s_venomMiasmas[slot].elapsed = 0.0f;
    s_venomMiasmas[slot].duration = duration > 0.05f ? duration : 2.0f;
    s_venomMiasmas[slot].pulse01 = 0.0f;
    return slot;
}

void VFX_VenomMiasma_SetPulse(int handle, float pulse01)
{
    if (handle >= 0 && handle < VENOM_MIASMA_MAX && s_venomMiasmas[handle].active) {
        s_venomMiasmas[handle].pulse01 = Clamp(pulse01, 0.0f, 1.0f);
    }
}

void VFX_VenomMiasma_Kill(int handle)
{
    if (handle >= 0 && handle < VENOM_MIASMA_MAX) s_venomMiasmas[handle].active = false;
}

static void VC_VenomMiasma_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < VENOM_MIASMA_MAX; i++) {
        if (!s_venomMiasmas[i].active) continue;
        s_venomMiasmas[i].elapsed += dt;
        if (s_venomMiasmas[i].pulse01 > 0.0f) {
            s_venomMiasmas[i].pulse01 = fmaxf(0.0f, s_venomMiasmas[i].pulse01 - dt * 1.45f);
        }
        if (s_venomMiasmas[i].elapsed >= s_venomMiasmas[i].duration) {
            s_venomMiasmas[i].active = false;
        }
    }
}

static void VC_VenomMiasma_Draw3D(Camera3D camera)
{
    (void)camera;
    for (int i = 0; i < VENOM_MIASMA_MAX; i++) {
        if (!s_venomMiasmas[i].active) continue;
        float t01 = s_venomMiasmas[i].duration > 0.0f
            ? (s_venomMiasmas[i].elapsed / s_venomMiasmas[i].duration) : 1.0f;
        VenomMiasma_DrawInternal(s_venomMiasmas[i].center, t01, s_venomMiasmas[i].elapsed,
                                 s_venomMiasmas[i].pulse01, &s_venomMiasmas[i].cfg);
    }
}
