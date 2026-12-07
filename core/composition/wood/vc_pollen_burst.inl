// ── Wood Primary: Pooled Multi-Instance Flower & Toxic Pollen Burst ──────────
// Dual-pass single-batch airy powdery dust veil (6 lobes) + up to 44 multi-grain
// twinkling pollen clusters (~176 suspended grains/burst with aerodynamic drag
// hang-time). Supports both VFX_POLLEN_FLOWER (Phấn Hoa) & VFX_POLLEN_VENOM
// (Phấn Độc) in directional CONE and ambient CLOUD modes. Pool of 12 slots.

#define POLLEN_BURST_MAX_INST      12
#define POLLEN_BURST_VEIL_COUNT    6
#define POLLEN_BURST_MAX_CLUSTERS  44

typedef struct {
    bool active;
    Vector3 origin;
    Vector3 dir;
    VFX_PollenConfig cfg;
    float elapsed;
    float duration;
} VC_PollenBurstInst;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int glowColorLoc;
    int accentColorLoc;
    int motionLoc;
    int paramsLoc;
    bool attempted;
    bool loaded;
} VC_PollenBurstShader;

static VC_PollenBurstInst s_pollenBursts[POLLEN_BURST_MAX_INST] = {0};
static VC_PollenBurstShader s_pollenBurstShader = {0};
static VFX_PollenConfig s_livePollenCfg;
static bool s_livePollenInit = false;

static const char *const s_pollenVariantNames[2] = {
    "Flower",
    "Venom"
};

static const char *const s_pollenModeNames[2] = {
    "Cone",
    "Cloud"
};

static float PollenBurst_Hash(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static bool PollenBurst_EnsureShader(void)
{
    if (s_pollenBurstShader.attempted) return s_pollenBurstShader.loaded;
    s_pollenBurstShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/pollen_burst.vs", "core/shaders/pollen_burst.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_pollenBurstShader.shader = sh;
    s_pollenBurstShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_pollenBurstShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_pollenBurstShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_pollenBurstShader.accentColorLoc = GetShaderLocation(sh, "u_accentColor");
    s_pollenBurstShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_pollenBurstShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_pollenBurstShader.loaded = true;
    return true;
}

VFX_PollenConfig VFX_PollenBurst_DefaultConfig(void)
{
    return (VFX_PollenConfig){
        .variant = VFX_POLLEN_VENOM,
        .mode = VFX_POLLEN_CONE,
        .radius = 2.00f,
        .clusterCount = 38,
        .veilDensity = 0.95f,
        .emissionGain = 2.25f,
        .driftSpeed = 0.72f,
        .seed = 6.31f
    };
}

VFX_PollenConfig *VFX_PollenBurst_GetLiveConfig(void)
{
    if (!s_livePollenInit) {
        s_livePollenCfg = VFX_PollenBurst_DefaultConfig();
        s_livePollenInit = true;
    }
    return &s_livePollenCfg;
}

int VFX_PollenBurst_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_PollenConfig *c = (VFX_PollenConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Pollen", .type = VFX_PARAM_ENUM,
            .valPtr = &c->variant, .minInt = 0, .maxInt = 1,
            .enumNames = s_pollenVariantNames, .enumCount = 2
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Mode", .group = "Pollen", .type = VFX_PARAM_ENUM,
            .valPtr = &c->mode, .minInt = 0, .maxInt = 1,
            .enumNames = s_pollenModeNames, .enumCount = 2
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Pollen", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.5f, .maxFloat = 4.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Clusters", .group = "Pollen", .type = VFX_PARAM_INT,
            .valPtr = &c->clusterCount, .minInt = 8, .maxInt = POLLEN_BURST_MAX_CLUSTERS, .stepFloat = 2.0f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Density", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->veilDensity, .minFloat = 0.25f, .maxFloat = 2.0f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Emission", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->emissionGain, .minFloat = 0.0f, .maxFloat = 4.0f, .stepFloat = 0.1f
        };
    }
    return n;
}

static void PollenBurst_EmitQuad(Vector3 center, Vector3 camRight, Vector3 camUp,
                                 float halfSize, int quadIdx, float localT)
{
    Vector3 rx = Vector3Scale(camRight, halfSize);
    Vector3 uy = Vector3Scale(camUp, halfSize);
    Vector3 v0 = Vector3Subtract(Vector3Subtract(center, rx), uy);
    Vector3 v1 = Vector3Subtract(Vector3Add(center, rx), uy);
    Vector3 v2 = Vector3Add(Vector3Add(center, rx), uy);
    Vector3 v3 = Vector3Add(Vector3Subtract(center, rx), uy);

    int lifeQuant = (int)Clamp(localT * 100.0f + 0.5f, 0.0f, 100.0f);
    float uBase = (float)quadIdx * 2.0f;
    float vBase = (float)lifeQuant * 2.0f;

    rlTexCoord2f(uBase + 0.0f, vBase + 0.0f); rlVertex3f(v0.x, v0.y, v0.z);
    rlTexCoord2f(uBase + 1.0f, vBase + 0.0f); rlVertex3f(v1.x, v1.y, v1.z);
    rlTexCoord2f(uBase + 1.0f, vBase + 1.0f); rlVertex3f(v2.x, v2.y, v2.z);

    rlTexCoord2f(uBase + 0.0f, vBase + 0.0f); rlVertex3f(v0.x, v0.y, v0.z);
    rlTexCoord2f(uBase + 1.0f, vBase + 1.0f); rlVertex3f(v2.x, v2.y, v2.z);
    rlTexCoord2f(uBase + 0.0f, vBase + 1.0f); rlVertex3f(v3.x, v3.y, v3.z);
}

static void PollenBurst_DrawInternal(Vector3 origin, Vector3 dir, float t01, float ageSec,
                                     const VFX_PollenConfig *cfgPtr, Camera3D cam)
{
    VFX_PollenConfig cfg = cfgPtr ? *cfgPtr : VFX_PollenBurst_DefaultConfig();
    t01 = Clamp(t01, 0.0f, 1.0f);
    int clusters = cfg.clusterCount;
    if (clusters < 6) clusters = 6;
    if (clusters > POLLEN_BURST_MAX_CLUSTERS) clusters = POLLEN_BURST_MAX_CLUSTERS;
    float radius = cfg.radius > 0.35f ? cfg.radius : 0.35f;

    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f)
        ? Vector3Normalize(dir)
        : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 flatFwd = { fwd.x, 0.0f, fwd.z };
    flatFwd = (Vector3LengthSqr(flatFwd) > 1e-6f) ? Vector3Normalize(flatFwd) : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 rightWorld = Vector3Normalize(Vector3CrossProduct(flatFwd, (Vector3){ 0.0f, 1.0f, 0.0f }));

    Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 camRight = Vector3CrossProduct(camFwd, cam.up);
    if (Vector3LengthSqr(camRight) < 1e-5f) camRight = (Vector3){ 1.0f, 0.0f, 0.0f };
    camRight = Vector3Normalize(camRight);
    Vector3 camUp = Vector3Normalize(Vector3CrossProduct(camRight, camFwd));

    /* Resolve Flower Pollen (Phấn Hoa) vs Toxic Pollen (Phấn Độc) palettes */
    Vector3 shadowCol, bodyCol, glowCol, accentCol;
    if (cfg.variant == VFX_POLLEN_FLOWER) {
        shadowCol = (Vector3){ 0.420f, 0.245f, 0.070f }; // Warm honey-ochre carrier (darkens white snow/sky)
        bodyCol   = (Vector3){ 0.850f, 0.610f, 0.220f }; // Golden blossom powder
        glowCol   = (Vector3){ 1.000f, 0.910f, 0.460f }; // Luminous flower pollen gold
        accentCol = (Vector3){ 1.000f, 0.720f, 0.560f }; // Soft peach-blossom shimmer
    } else {
        shadowCol = (Vector3){ 0.032f, 0.120f, 0.068f }; // Obsidian-jade toxic powder carrier
        bodyCol   = (Vector3){ 0.140f, 0.530f, 0.225f }; // Malachite venom pollen dust
        glowCol   = (Vector3){ 0.700f, 1.000f, 0.360f }; // Bioluminescent chartreuse-gold pollen
        accentCol = (Vector3){ 0.720f, 0.420f, 0.980f }; // Subtle toxic nightshade violet glint
    }

    unsigned int seedBase = (unsigned int)(fabsf(cfg.seed) * 1000.0f) + 137u;
    bool hasShader = PollenBurst_EnsureShader();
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
            SkillManager_BeginShader(s_pollenBurstShader.shader);
            float sh[3]  = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3]  = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3]  = { glowCol.x,   glowCol.y,   glowCol.z };
            float ac[3]  = { accentCol.x, accentCol.y, accentCol.z };
            float mot[4] = { t01, ageSec, (float)cfg.variant, 0.0f };
            float prm[4] = { cfg.veilDensity, cfg.emissionGain, cfg.seed, (float)pass };
            if (s_pollenBurstShader.shadowColorLoc >= 0) SetShaderValue(s_pollenBurstShader.shader, s_pollenBurstShader.shadowColorLoc, sh,  SHADER_UNIFORM_VEC3);
            if (s_pollenBurstShader.bodyColorLoc >= 0)   SetShaderValue(s_pollenBurstShader.shader, s_pollenBurstShader.bodyColorLoc,   bd,  SHADER_UNIFORM_VEC3);
            if (s_pollenBurstShader.glowColorLoc >= 0)   SetShaderValue(s_pollenBurstShader.shader, s_pollenBurstShader.glowColorLoc,   gl,  SHADER_UNIFORM_VEC3);
            if (s_pollenBurstShader.accentColorLoc >= 0) SetShaderValue(s_pollenBurstShader.shader, s_pollenBurstShader.accentColorLoc, ac,  SHADER_UNIFORM_VEC3);
            if (s_pollenBurstShader.motionLoc >= 0)      SetShaderValue(s_pollenBurstShader.shader, s_pollenBurstShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_pollenBurstShader.paramsLoc >= 0)      SetShaderValue(s_pollenBurstShader.shader, s_pollenBurstShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(-camFwd.x, -camFwd.y, -camFwd.z);

        /* Layer A: Airy powdery pollen dust veil (indices 0..5) */
        float veilDrag = 1.0f - expf(-t01 * 3.6f);
        for (int i = 0; i < POLLEN_BURST_VEIL_COUNT; i++) {
            float h0 = PollenBurst_Hash(seedBase + (unsigned int)i * 23u);
            float h1 = PollenBurst_Hash(seedBase + (unsigned int)i * 59u + 7u);
            float frac = (float)i / (float)(POLLEN_BURST_VEIL_COUNT - 1);

            Vector3 p = origin;
            if (cfg.mode == VFX_POLLEN_CONE) {
                float fwdDist = (0.14f + 0.86f * frac) * radius * veilDrag;
                float sideSpread = (h0 - 0.5f) * 2.0f * (0.14f + 0.34f * frac) * radius * veilDrag;
                p = Vector3Add(origin, Vector3Add(Vector3Scale(fwd, fwdDist), Vector3Scale(rightWorld, sideSpread)));
                p.y += (h1 - 0.35f) * 0.28f * radius + 0.14f * cfg.driftSpeed * t01;
            } else {
                float ang = frac * (2.0f * PI) + h0 * 0.7f;
                float rDist = (0.12f + 0.58f * h1) * radius * (0.45f + 0.55f * veilDrag);
                p.x += cosf(ang) * rDist;
                p.z += sinf(ang) * rDist;
                p.y += 0.12f + 0.35f * h0 * radius + 0.22f * cfg.driftSpeed * t01;
            }
            float gY = VFX_GroundHeightFromMap(p.x, p.z, NULL);
            if (gY > -1000.0f && p.y < gY + 0.22f) p.y = gY + 0.22f;

            float halfSize = radius * (0.24f + 0.20f * frac + 0.06f * h1) * (0.55f + 0.55f * veilDrag);
            PollenBurst_EmitQuad(p, camRight, camUp, halfSize, i, t01);
        }

        /* Layer B: Shimmering multi-grain pollen clusters (indices 6..6+clusters-1) */
        for (int i = 0; i < clusters; i++) {
            float h0 = PollenBurst_Hash(seedBase + (unsigned int)i * 31u + 19u);
            float h1 = PollenBurst_Hash(seedBase + (unsigned int)i * 71u + 37u);
            float h2 = PollenBurst_Hash(seedBase + (unsigned int)i * 107u + 53u);
            float h3 = PollenBurst_Hash(seedBase + (unsigned int)i * 151u + 89u);

            float stagger = h0 * 0.22f;
            float span = 0.66f + 0.16f * h1;
            float localT = (t01 - stagger) / span;
            if (localT <= 0.0f || localT >= 1.0f) continue;

            /* Fast initial palm-wind impulse -> strong aerodynamic drag hang-time */
            float drag = 1.0f - expf(-localT * (3.2f + 1.6f * h2));
            Vector3 p = origin;
            if (cfg.mode == VFX_POLLEN_CONE) {
                float coneAng = (h1 - 0.5f) * 2.0f * (30.0f * DEG2RAD);
                Vector3 ray = Vector3Add(Vector3Scale(fwd, cosf(coneAng)), Vector3Scale(rightWorld, sinf(coneAng)));
                float reach = (0.20f + 0.96f * h3) * radius * drag;
                float curlSide = sinf(localT * 4.8f + h0 * 6.2831f) * 0.14f * cfg.driftSpeed;
                float curlUp   = (h2 - 0.32f) * (0.26f + 0.42f * drag) * radius
                               + (0.18f + 0.24f * h0) * cfg.driftSpeed * localT;
                p = Vector3Add(origin, Vector3Add(Vector3Scale(ray, reach), Vector3Scale(rightWorld, curlSide)));
                p.y += curlUp;
            } else {
                float ang = ((float)i / (float)clusters) * (2.0f * PI) + h0 * 0.9f + localT * 0.65f * cfg.driftSpeed;
                float rDist = (0.12f + 0.88f * sqrtf(h2)) * radius * (0.45f + 0.55f * drag);
                p.x += cosf(ang) * rDist;
                p.z += sinf(ang) * rDist;
                p.y += 0.10f + 0.55f * h3 * radius + (0.22f + 0.35f * h1) * cfg.driftSpeed * localT;
            }

            float gY = VFX_GroundHeightFromMap(p.x, p.z, NULL);
            if (gY > -1000.0f && p.y < gY + 0.10f) p.y = gY + 0.10f;

            float halfSize = (0.16f + 0.14f * h3) * Clamp(radius * 0.52f, 0.65f, 1.35f);
            PollenBurst_EmitQuad(p, camRight, camUp, halfSize, POLLEN_BURST_VEIL_COUNT + i, localT);
        }

        rlEnd();
        rlDrawRenderBatchActive();

        if (hasShader) SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposePollenBurstEx(Vector3 origin, Vector3 dir, float t01,
                              const VFX_PollenConfig *cfgPtr)
{
    VFX_PollenConfig cfg = cfgPtr ? *cfgPtr : VFX_PollenBurst_DefaultConfig();
    PollenBurst_DrawInternal(origin, dir, t01, t01 * 1.45f, &cfg, camera);
}

void VFX_ComposePollenBurst(Vector3 origin, Vector3 dir, VFX_PollenVariant variant, float radius, float t01)
{
    VFX_PollenConfig cfg = VFX_PollenBurst_DefaultConfig();
    cfg.variant = variant;
    cfg.radius = radius;
    VFX_ComposePollenBurstEx(origin, dir, t01, &cfg);
}

int VFX_PollenBurst_SpawnEx(Vector3 origin, Vector3 dir,
                            const VFX_PollenConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < POLLEN_BURST_MAX_INST; i++) {
        if (!s_pollenBursts[i].active) { slot = i; break; }
        float t = s_pollenBursts[i].duration > 0.0f ? (s_pollenBursts[i].elapsed / s_pollenBursts[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    VFX_PollenConfig cfg = cfgPtr ? *cfgPtr : VFX_PollenBurst_DefaultConfig();
    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f) ? Vector3Normalize(dir) : (Vector3){ 1.0f, 0.0f, 0.0f };
    s_pollenBursts[slot] = (VC_PollenBurstInst){
        .active = true,
        .origin = origin,
        .dir = fwd,
        .cfg = cfg,
        .elapsed = 0.0f,
        .duration = duration > 0.08f ? duration : 0.85f
    };
    return slot;
}

void VFX_PollenBurst_Kill(int handle)
{
    if (handle >= 0 && handle < POLLEN_BURST_MAX_INST) s_pollenBursts[handle].active = false;
}

static void VC_PollenBurst_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < POLLEN_BURST_MAX_INST; i++) {
        if (!s_pollenBursts[i].active) continue;
        s_pollenBursts[i].elapsed += dt;
        if (s_pollenBursts[i].elapsed >= s_pollenBursts[i].duration) {
            s_pollenBursts[i].active = false;
        }
    }
}

static void VC_PollenBurst_Draw3D(Camera3D cam)
{
    for (int i = 0; i < POLLEN_BURST_MAX_INST; i++) {
        if (!s_pollenBursts[i].active) continue;
        float t01 = s_pollenBursts[i].duration > 0.0f
            ? (s_pollenBursts[i].elapsed / s_pollenBursts[i].duration)
            : 1.0f;
        PollenBurst_DrawInternal(s_pollenBursts[i].origin, s_pollenBursts[i].dir,
                                 t01, s_pollenBursts[i].elapsed, &s_pollenBursts[i].cfg, cam);
    }
}
