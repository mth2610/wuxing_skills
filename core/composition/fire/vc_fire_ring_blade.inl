// ── Fire Primary: Spinning Fiery Chakram Ring Blade (VFX_FireRingBlade) ──────
// Dual-pass charred-obsidian + solar-corona spinning chakram ring for curving
// twin-arc scissor throws (Move 2: Liệt Hỏa Xung Thiên Chưởng).

#define FIRE_RING_BLADE_MAX    10
#define FIRE_RING_BLADE_SLICES 44
#define FIRE_RING_BLADE_RINGS  6

typedef struct {
    bool active;
    int id;
    Vector3 pos;
    Vector3 forward;
    VFX_FireRingBladeConfig cfg;
    float elapsed;
    float duration;
} VC_FireRingBladeInst;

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
} VC_FireRingBladeShader;

static VC_FireRingBladeInst s_fireRingBlades[FIRE_RING_BLADE_MAX] = {0};
static VC_FireRingBladeShader s_fireRingBladeShader = {0};
static VFX_FireRingBladeConfig s_liveFireRingCfg;
static bool s_liveFireRingInit = false;
static int s_fireRingNextId = 1;

static bool FireRingBlade_EnsureShader(void)
{
    if (s_fireRingBladeShader.attempted) return s_fireRingBladeShader.loaded;
    s_fireRingBladeShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/fire_ring_blade.vs", "core/shaders/fire_ring_blade.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_fireRingBladeShader.shader         = sh;
    s_fireRingBladeShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_fireRingBladeShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_fireRingBladeShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_fireRingBladeShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_fireRingBladeShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_fireRingBladeShader.renderLoc      = GetShaderLocation(sh, "u_render");
    s_fireRingBladeShader.loaded         = true;
    return true;
}

VFX_FireRingBladeConfig VFX_FireRingBlade_DefaultConfig(void)
{
    return (VFX_FireRingBladeConfig){
        .radius       = 0.86f,
        .innerRatio   = 0.34f,
        .tiltDeg      = 16.0f,
        .spinSpeed    = 13.5f,
        .bladeTeeth   = 5.0f,
        .density      = 1.22f,
        .emissionGain = 2.75f,
        .spinSign     = 1.0f,
        .seed         = 2.13f
    };
}

VFX_FireRingBladeConfig *VFX_FireRingBlade_GetLiveConfig(void)
{
    if (!s_liveFireRingInit) {
        s_liveFireRingCfg = VFX_FireRingBlade_DefaultConfig();
        s_liveFireRingInit = true;
    }
    return &s_liveFireRingCfg;
}

int VFX_FireRingBlade_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_FireRingBladeConfig *c = (VFX_FireRingBladeConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Fire Ring Blade", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->radius, .minFloat = 0.35f, .maxFloat = 2.2f, .stepFloat = 0.05f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Tilt Deg", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->tiltDeg, .minFloat = -60.0f, .maxFloat = 60.0f, .stepFloat = 2.0f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Teeth", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->bladeTeeth, .minFloat = 3.0f, .maxFloat = 9.0f, .stepFloat = 1.0f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Density", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->density, .minFloat = 0.25f, .maxFloat = 2.2f, .stepFloat = 0.05f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Emission", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->emissionGain, .minFloat = 0.0f, .maxFloat = 4.5f, .stepFloat = 0.1f
    };
    return n;
}

static void FireRingBlade_DrawInternal(Vector3 pos, Vector3 forward, float t01, float ageSec,
                                       const VFX_FireRingBladeConfig *cfgPtr)
{
    VFX_FireRingBladeConfig cfg = cfgPtr ? *cfgPtr : VFX_FireRingBlade_DefaultConfig();
    t01 = Clamp(t01, 0.0f, 1.0f);

    Vector3 fwd = { forward.x, 0.0f, forward.z };
    if (Vector3LengthSqr(fwd) < 1e-6f) fwd = (Vector3){ 0.0f, 0.0f, 1.0f };
    else fwd = Vector3Normalize(fwd);

    Vector3 worldUp = { 0.0f, 1.0f, 0.0f };
    Vector3 rightAxis = Vector3Normalize(Vector3CrossProduct(worldUp, fwd));
    float tiltRad = Clamp(cfg.tiltDeg, -75.0f, 75.0f) * DEG2RAD;
    Vector3 discNormal = Vector3Normalize(Vector3Add(Vector3Scale(worldUp, cosf(tiltRad)),
                                                     Vector3Scale(rightAxis, sinf(tiltRad))));
    Vector3 uAxis = Vector3Normalize(Vector3CrossProduct(discNormal, fwd));
    Vector3 vAxis = Vector3Normalize(Vector3CrossProduct(uAxis, discNormal));

    float outerR = fmaxf(cfg.radius, 0.25f) * (0.72f + 0.28f * Clamp(t01 * 5.0f, 0.0f, 1.0f));
    float innerR = outerR * Clamp(cfg.innerRatio, 0.12f, 0.72f);
    float spinSign = (cfg.spinSign < 0.0f) ? -1.0f : 1.0f;
    float spinRad = ageSec * cfg.spinSpeed * spinSign;

    Vector3 shadowCol = { 0.042f, 0.015f, 0.014f };
    Vector3 bodyCol   = { 0.880f, 0.240f, 0.065f };
    Vector3 glowCol   = { 1.000f, 0.860f, 0.440f };

    bool hasShader = FireRingBlade_EnsureShader();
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
            SkillManager_BeginShader(s_fireRingBladeShader.shader);
            float sh[3] = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3] = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3] = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, spinRad, cfg.bladeTeeth };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, 0.0f };
            float rnd[4] = { (float)pass, 1.0f, 0.0f, 0.0f };
            if (s_fireRingBladeShader.shadowColorLoc >= 0) SetShaderValue(s_fireRingBladeShader.shader, s_fireRingBladeShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_fireRingBladeShader.bodyColorLoc >= 0)   SetShaderValue(s_fireRingBladeShader.shader, s_fireRingBladeShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_fireRingBladeShader.glowColorLoc >= 0)   SetShaderValue(s_fireRingBladeShader.shader, s_fireRingBladeShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_fireRingBladeShader.motionLoc >= 0)      SetShaderValue(s_fireRingBladeShader.shader, s_fireRingBladeShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_fireRingBladeShader.paramsLoc >= 0)      SetShaderValue(s_fireRingBladeShader.shader, s_fireRingBladeShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
            if (s_fireRingBladeShader.renderLoc >= 0)      SetShaderValue(s_fireRingBladeShader.shader, s_fireRingBladeShader.renderLoc,      rnd, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(discNormal.x, discNormal.y, discNormal.z);

        for (int ri = 0; ri < FIRE_RING_BLADE_RINGS; ri++) {
            float rn0 = (float)ri / (float)FIRE_RING_BLADE_RINGS;
            float rn1 = (float)(ri + 1) / (float)FIRE_RING_BLADE_RINGS;
            float r0 = Lerp(innerR, outerR, rn0);
            float r1 = Lerp(innerR, outerR, rn1);
            /* Subtle aerodynamic camber arch across the blade section */
            float h0 = sinf(rn0 * PI) * 0.09f * outerR;
            float h1 = sinf(rn1 * PI) * 0.09f * outerR;

            for (int si = 0; si < FIRE_RING_BLADE_SLICES; si++) {
                float u0 = (float)si / (float)FIRE_RING_BLADE_SLICES;
                float u1 = (float)(si + 1) / (float)FIRE_RING_BLADE_SLICES;
                float a0 = u0 * (2.0f * PI);
                float a1 = u1 * (2.0f * PI);
                float c0 = cosf(a0), s0 = sinf(a0);
                float c1 = cosf(a1), s1 = sinf(a1);

                Vector3 d0 = Vector3Add(Vector3Scale(uAxis, c0), Vector3Scale(vAxis, s0));
                Vector3 d1 = Vector3Add(Vector3Scale(uAxis, c1), Vector3Scale(vAxis, s1));
                Vector3 n0 = Vector3Scale(discNormal, h0);
                Vector3 n1 = Vector3Scale(discNormal, h1);

                Vector3 p00 = Vector3Add(Vector3Add(pos, n0), Vector3Scale(d0, r0));
                Vector3 p01 = Vector3Add(Vector3Add(pos, n0), Vector3Scale(d1, r0));
                Vector3 p10 = Vector3Add(Vector3Add(pos, n1), Vector3Scale(d0, r1));
                Vector3 p11 = Vector3Add(Vector3Add(pos, n1), Vector3Scale(d1, r1));

                rlTexCoord2f(u0, rn0); rlVertex3f(p00.x, p00.y, p00.z);
                rlTexCoord2f(u0, rn1); rlVertex3f(p10.x, p10.y, p10.z);
                rlTexCoord2f(u1, rn1); rlVertex3f(p11.x, p11.y, p11.z);

                rlTexCoord2f(u0, rn0); rlVertex3f(p00.x, p00.y, p00.z);
                rlTexCoord2f(u1, rn1); rlVertex3f(p11.x, p11.y, p11.z);
                rlTexCoord2f(u1, rn0); rlVertex3f(p01.x, p01.y, p01.z);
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

void VFX_ComposeFireRingBladeEx(Vector3 pos, Vector3 forward, float t01,
                                const VFX_FireRingBladeConfig *cfg)
{
    FireRingBlade_DrawInternal(pos, forward, t01, t01 * 1.35f, cfg);
}

void VFX_ComposeFireRingBlade(Vector3 pos, Vector3 forward, float radius, float t01)
{
    VFX_FireRingBladeConfig cfg = VFX_FireRingBlade_DefaultConfig();
    if (radius > 0.2f) cfg.radius = radius;
    VFX_ComposeFireRingBladeEx(pos, forward, t01, &cfg);
}

int VFX_FireRingBlade_SpawnEx(Vector3 pos, Vector3 forward,
                              const VFX_FireRingBladeConfig *cfgPtr, float duration)
{
    int slot = -1;
    for (int i = 0; i < FIRE_RING_BLADE_MAX; i++) {
        if (!s_fireRingBlades[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    VC_FireRingBladeInst *inst = &s_fireRingBlades[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active   = true;
    inst->id       = s_fireRingNextId++;
    inst->pos      = pos;
    inst->forward  = forward;
    inst->cfg      = cfgPtr ? *cfgPtr : VFX_FireRingBlade_DefaultConfig();
    inst->duration = duration > 0.06f ? duration : 0.45f;
    return inst->id;
}

void VFX_FireRingBlade_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < FIRE_RING_BLADE_MAX; i++) {
        if (s_fireRingBlades[i].active && s_fireRingBlades[i].id == handle) {
            s_fireRingBlades[i].active = false;
            return;
        }
    }
}

static void VC_FireRingBlade_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < FIRE_RING_BLADE_MAX; i++) {
        if (!s_fireRingBlades[i].active) continue;
        s_fireRingBlades[i].elapsed += dt;
        if (s_fireRingBlades[i].elapsed >= s_fireRingBlades[i].duration) {
            s_fireRingBlades[i].active = false;
        }
    }
}

static void VC_FireRingBlade_Draw3D(Camera3D camera)
{
    (void)camera;
    for (int i = 0; i < FIRE_RING_BLADE_MAX; i++) {
        VC_FireRingBladeInst *inst = &s_fireRingBlades[i];
        if (!inst->active) continue;
        float t01 = inst->duration > 0.0f ? Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f) : 1.0f;
        FireRingBlade_DrawInternal(inst->pos, inst->forward, t01, inst->elapsed, &inst->cfg);
    }
}
