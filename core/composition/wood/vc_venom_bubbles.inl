// ── Wood Primary: Pooled Multi-Instance Popping Toxic Bubble Swarm ──────────
// Single-batch dual-pass rising & popping iridescent toxic bubbles (1 draw call
// per pass for up to 24 bubbles via UV-packed index & lifecycle bucket).
// Pool of 12 slots, zero heap allocations.

#define VENOM_BUBBLES_MAX_INST   12
#define VENOM_BUBBLES_MAX_COUNT  24

typedef struct {
    bool active;
    Vector3 origin;
    Vector3 dir;
    VFX_VenomBubblesConfig cfg;
    float elapsed;
    float duration;
} VC_VenomBubblesInst;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int glowColorLoc;
    int motionLoc;
    int paramsLoc;
    bool attempted;
    bool loaded;
} VC_VenomBubblesShader;

static VC_VenomBubblesInst s_venomBubbles[VENOM_BUBBLES_MAX_INST] = {0};
static VC_VenomBubblesShader s_venomBubblesShader = {0};
static VFX_VenomBubblesConfig s_liveVenomBubblesCfg;
static bool s_liveVenomBubblesInit = false;

static const char *const s_venomBubblesModeNames[2] = {
    "Cone",
    "Field"
};

static float VenomBubbles_Hash(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static float VenomBubbles_Smoothstep(float e0, float e1, float x)
{
    float t = Clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static bool VenomBubbles_EnsureShader(void)
{
    if (s_venomBubblesShader.attempted) return s_venomBubblesShader.loaded;
    s_venomBubblesShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/venom_bubbles.vs", "core/shaders/venom_bubbles.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_venomBubblesShader.shader = sh;
    s_venomBubblesShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_venomBubblesShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_venomBubblesShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_venomBubblesShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_venomBubblesShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_venomBubblesShader.loaded = true;
    return true;
}

VFX_VenomBubblesConfig VFX_VenomBubbles_DefaultConfig(void)
{
    return (VFX_VenomBubblesConfig){
        .mode = VFX_VENOM_BUBBLES_FIELD,
        .radius = 2.0f,
        .bubbleCount = 20,
        .minSize = 0.09f,
        .maxSize = 0.24f,
        .riseSpeed = 1.35f,
        .density = 1.15f,
        .emissionGain = 2.15f,
        .seed = 5.17f
    };
}

VFX_VenomBubblesConfig *VFX_VenomBubbles_GetLiveConfig(void)
{
    if (!s_liveVenomBubblesInit) {
        s_liveVenomBubblesCfg = VFX_VenomBubbles_DefaultConfig();
        s_liveVenomBubblesInit = true;
    }
    return &s_liveVenomBubblesCfg;
}

int VFX_VenomBubbles_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_VenomBubblesConfig *c = (VFX_VenomBubblesConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Mode", .group = "Bubbles", .type = VFX_PARAM_ENUM,
            .valPtr = &c->mode, .minInt = 0, .maxInt = 1,
            .enumNames = s_venomBubblesModeNames, .enumCount = 2
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Bubbles", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.4f, .maxFloat = 5.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Count", .group = "Bubbles", .type = VFX_PARAM_INT,
            .valPtr = &c->bubbleCount, .minInt = 4, .maxInt = VENOM_BUBBLES_MAX_COUNT, .stepFloat = 1.0f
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
    return n;
}

static void VenomBubbles_DrawInternal(Vector3 origin, Vector3 dir, float t01, float ageSec,
                                      const VFX_VenomBubblesConfig *cfgPtr, Camera3D cam)
{
    VFX_VenomBubblesConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomBubbles_DefaultConfig();
    t01 = Clamp(t01, 0.0f, 1.0f);
    int count = cfg.bubbleCount;
    if (count < 4) count = 4;
    if (count > VENOM_BUBBLES_MAX_COUNT) count = VENOM_BUBBLES_MAX_COUNT;
    float radius = cfg.radius > 0.25f ? cfg.radius : 0.25f;
    float minS = cfg.minSize > 0.03f ? cfg.minSize : 0.03f;
    float maxS = cfg.maxSize >= minS ? cfg.maxSize : minS;

    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f)
        ? Vector3Normalize((Vector3){ dir.x, 0.0f, dir.z })
        : (Vector3){ 0.0f, 0.0f, 1.0f };
    if (Vector3LengthSqr(fwd) < 1e-5f) fwd = (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 rightWorld = { -fwd.z, 0.0f, fwd.x };

    Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 camRight = Vector3CrossProduct(camFwd, cam.up);
    if (Vector3LengthSqr(camRight) < 1e-5f) camRight = (Vector3){ 1.0f, 0.0f, 0.0f };
    camRight = Vector3Normalize(camRight);
    Vector3 camUp = Vector3Normalize(Vector3CrossProduct(camRight, camFwd));

    unsigned int seedBase = (unsigned int)(fabsf(cfg.seed) * 1000.0f) + 53u;

    // Unified Five-Venom Độc Mặc & Bích Cổ palette
    Vector3 shadowCol = { 0.015f, 0.058f, 0.036f };
    Vector3 bodyCol   = { 0.110f, 0.460f, 0.190f };
    Vector3 glowCol   = { 0.510f, 1.000f, 0.390f };

    bool hasShader = VenomBubbles_EnsureShader();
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
            SkillManager_BeginShader(s_venomBubblesShader.shader);
            float sh[3]  = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3]  = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3]  = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, 1.0f, 0.0f };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, (float)pass };
            if (s_venomBubblesShader.shadowColorLoc >= 0) SetShaderValue(s_venomBubblesShader.shader, s_venomBubblesShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_venomBubblesShader.bodyColorLoc >= 0)   SetShaderValue(s_venomBubblesShader.shader, s_venomBubblesShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_venomBubblesShader.glowColorLoc >= 0)   SetShaderValue(s_venomBubblesShader.shader, s_venomBubblesShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_venomBubblesShader.motionLoc >= 0)      SetShaderValue(s_venomBubblesShader.shader, s_venomBubblesShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_venomBubblesShader.paramsLoc >= 0)      SetShaderValue(s_venomBubblesShader.shader, s_venomBubblesShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(-camFwd.x, -camFwd.y, -camFwd.z);

        for (int i = 0; i < count; i++) {
            float h0 = VenomBubbles_Hash(seedBase + (unsigned int)i * 29u);
            float h1 = VenomBubbles_Hash(seedBase + (unsigned int)i * 67u + 11u);
            float h2 = VenomBubbles_Hash(seedBase + (unsigned int)i * 101u + 23u);
            float h3 = VenomBubbles_Hash(seedBase + (unsigned int)i * 149u + 37u);

            // Staggered lifecycle so bubbles continually rise and pop throughout duration
            float stagger = h0 * 0.36f;
            float lifeSpan = 0.52f + h1 * 0.16f;
            float localT = (t01 - stagger) / lifeSpan;
            if (localT <= 0.0f || localT >= 1.0f) continue;

            Vector3 center = origin;
            if (cfg.mode == VFX_VENOM_BUBBLES_CONE) {
                float coneAng = (h2 - 0.5f) * 2.0f * (40.0f * DEG2RAD);
                float cA = cosf(coneAng), sA = sinf(coneAng);
                Vector3 ray = Vector3Add(Vector3Scale(fwd, cA), Vector3Scale(rightWorld, sA));
                float baseDist = (0.14f + 0.68f * h3) * radius;
                float pushDist = (0.18f + 0.30f * h1) * radius * localT;
                center = Vector3Add(origin, Vector3Scale(ray, baseDist + pushDist));
                float curl = sinf(localT * 5.4f + h0 * 6.28f) * 0.12f;
                center = Vector3Add(center, Vector3Scale(rightWorld, curl));
                center.y += 0.10f + 0.32f * h1 + cfg.riseSpeed * localT * (0.48f + 0.32f * h2);
            } else {
                float ang = ((float)i / (float)count) * (2.0f * PI) + h0 * 0.85f;
                float rDist = (0.16f + 0.84f * sqrtf(h2)) * radius;
                float driftAng = ang + localT * (0.55f + 0.35f * h3);
                center.x += cosf(driftAng) * rDist;
                center.z += sinf(driftAng) * rDist;
                center.y += 0.08f + 0.25f * h3 + cfg.riseSpeed * localT * (0.62f + 0.45f * h1);
            }

            float gY = VFX_GroundHeightFromMap(center.x, center.z, NULL);
            if (gY > -1000.0f && center.y < gY + 0.12f) center.y = gY + 0.12f;

            float baseR = minS + (maxS - minS) * h3;
            float inflateScale = 0.52f + 0.48f * VenomBubbles_Smoothstep(0.0f, 0.18f, localT);
            float popExpand = 1.0f + 0.26f * VenomBubbles_Smoothstep(0.76f, 0.96f, localT);
            float halfSize = baseR * inflateScale * popExpand * 1.18f;

            Vector3 rx = Vector3Scale(camRight, halfSize);
            Vector3 uy = Vector3Scale(camUp, halfSize);
            Vector3 v0 = Vector3Subtract(Vector3Subtract(center, rx), uy);
            Vector3 v1 = Vector3Subtract(Vector3Add(center, rx), uy);
            Vector3 v2 = Vector3Add(Vector3Add(center, rx), uy);
            Vector3 v3 = Vector3Add(Vector3Subtract(center, rx), uy);

            int lifeQuant = (int)Clamp(localT * 100.0f + 0.5f, 0.0f, 100.0f);
            float uBase = (float)i * 2.0f;
            float vBase = (float)lifeQuant * 2.0f;

            rlTexCoord2f(uBase + 0.0f, vBase + 0.0f); rlVertex3f(v0.x, v0.y, v0.z);
            rlTexCoord2f(uBase + 1.0f, vBase + 0.0f); rlVertex3f(v1.x, v1.y, v1.z);
            rlTexCoord2f(uBase + 1.0f, vBase + 1.0f); rlVertex3f(v2.x, v2.y, v2.z);

            rlTexCoord2f(uBase + 0.0f, vBase + 0.0f); rlVertex3f(v0.x, v0.y, v0.z);
            rlTexCoord2f(uBase + 1.0f, vBase + 1.0f); rlVertex3f(v2.x, v2.y, v2.z);
            rlTexCoord2f(uBase + 0.0f, vBase + 1.0f); rlVertex3f(v3.x, v3.y, v3.z);
        }

        rlEnd();
        rlDrawRenderBatchActive();

        if (hasShader) SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeVenomBubblesEx(Vector3 origin, Vector3 dir, float t01,
                               const VFX_VenomBubblesConfig *cfgPtr)
{
    VFX_VenomBubblesConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomBubbles_DefaultConfig();
    VenomBubbles_DrawInternal(origin, dir, t01, t01 * 1.45f, &cfg, camera);
}

void VFX_ComposeVenomBubbles(Vector3 origin, Vector3 dir, float radius, float t01)
{
    VFX_VenomBubblesConfig cfg = VFX_VenomBubbles_DefaultConfig();
    cfg.radius = radius;
    VFX_ComposeVenomBubblesEx(origin, dir, t01, &cfg);
}

int VFX_VenomBubbles_SpawnEx(Vector3 origin, Vector3 dir,
                             const VFX_VenomBubblesConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < VENOM_BUBBLES_MAX_INST; i++) {
        if (!s_venomBubbles[i].active) { slot = i; break; }
        float t = s_venomBubbles[i].duration > 0.0f ? (s_venomBubbles[i].elapsed / s_venomBubbles[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    VFX_VenomBubblesConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomBubbles_DefaultConfig();
    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    s_venomBubbles[slot] = (VC_VenomBubblesInst){
        .active = true,
        .origin = origin,
        .dir = fwd,
        .cfg = cfg,
        .elapsed = 0.0f,
        .duration = duration > 0.08f ? duration : 0.90f
    };
    return slot;
}

void VFX_VenomBubbles_Kill(int handle)
{
    if (handle >= 0 && handle < VENOM_BUBBLES_MAX_INST) s_venomBubbles[handle].active = false;
}

static void VC_VenomBubbles_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < VENOM_BUBBLES_MAX_INST; i++) {
        if (!s_venomBubbles[i].active) continue;
        s_venomBubbles[i].elapsed += dt;
        if (s_venomBubbles[i].elapsed >= s_venomBubbles[i].duration) {
            s_venomBubbles[i].active = false;
        }
    }
}

static void VC_VenomBubbles_Draw3D(Camera3D cam)
{
    for (int i = 0; i < VENOM_BUBBLES_MAX_INST; i++) {
        if (!s_venomBubbles[i].active) continue;
        float t01 = s_venomBubbles[i].duration > 0.0f
            ? (s_venomBubbles[i].elapsed / s_venomBubbles[i].duration)
            : 1.0f;
        VenomBubbles_DrawInternal(s_venomBubbles[i].origin, s_venomBubbles[i].dir,
                                  t01, s_venomBubbles[i].elapsed, &s_venomBubbles[i].cfg, cam);
    }
}
