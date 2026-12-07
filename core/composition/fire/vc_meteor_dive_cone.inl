// ── Fire Primary: 3D Oriented Meteor Dive Bow-Shock Cone (VFX_MeteorDiveCone) ──
// Sculpted paraboloid atmospheric re-entry cone wrapping a headfirst aerial dive
// along any 3D plunge vector (singularity-free basis handles straight-down -Y).
// Dual-pass BODY (charred-soot atmospheric wake for bright-background darken%)
// + EMISSION (incandescent vermilion-to-white-gold bow shock & Mach rings).

#define METEOR_DIVE_MAX    8
#define METEOR_DIVE_SLICES 28
#define METEOR_DIVE_RINGS  12

typedef struct {
    bool active;
    int id;
    Vector3 tipPos;
    Vector3 diveDir;
    VFX_MeteorDiveConeConfig cfg;
    float elapsed;
    float duration;
    float pulse01;
    bool stopping;
    float fadeTimer;
} VC_MeteorDiveInst;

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
} VC_MeteorDiveShader;

static VC_MeteorDiveInst s_meteorDives[METEOR_DIVE_MAX] = {0};
static VC_MeteorDiveShader s_meteorDiveShader = {0};
static VFX_MeteorDiveConeConfig s_liveMeteorDiveCfg;
static bool s_liveMeteorDiveInit = false;
static int s_meteorDiveNextId = 1;

static bool MeteorDive_EnsureShader(void)
{
    if (s_meteorDiveShader.attempted) return s_meteorDiveShader.loaded;
    s_meteorDiveShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/meteor_dive_cone.vs", "core/shaders/meteor_dive_cone.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_meteorDiveShader.shader         = sh;
    s_meteorDiveShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_meteorDiveShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_meteorDiveShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_meteorDiveShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_meteorDiveShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_meteorDiveShader.renderLoc      = GetShaderLocation(sh, "u_render");
    s_meteorDiveShader.loaded         = true;
    return true;
}

VFX_MeteorDiveConeConfig VFX_MeteorDiveCone_DefaultConfig(void)
{
    return (VFX_MeteorDiveConeConfig){
        .material     = VC_MAT_FIRE,
        .length       = 2.45f,
        .radius       = 0.92f,
        .density      = 1.18f,
        .emissionGain = 2.65f,
        .swirlSpeed   = 2.25f,
        .pulseBoost   = 0.0f,
        .seed         = 1.73f
    };
}

VFX_MeteorDiveConeConfig *VFX_MeteorDiveCone_GetLiveConfig(void)
{
    if (!s_liveMeteorDiveInit) {
        s_liveMeteorDiveCfg = VFX_MeteorDiveCone_DefaultConfig();
        s_liveMeteorDiveInit = true;
    }
    return &s_liveMeteorDiveCfg;
}

int VFX_MeteorDiveCone_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_MeteorDiveConeConfig *c = (VFX_MeteorDiveConeConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Length", .group = "Meteor Cone", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->length, .minFloat = 0.8f, .maxFloat = 4.5f, .stepFloat = 0.1f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Meteor Cone", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->radius, .minFloat = 0.3f, .maxFloat = 2.0f, .stepFloat = 0.05f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Density", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->density, .minFloat = 0.25f, .maxFloat = 2.2f, .stepFloat = 0.05f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Emission", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->emissionGain, .minFloat = 0.0f, .maxFloat = 4.5f, .stepFloat = 0.1f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Swirl", .group = "Motion", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->swirlSpeed, .minFloat = 0.3f, .maxFloat = 5.0f, .stepFloat = 0.1f
    };
    return n;
}

static void MeteorDive_DrawInternal(Vector3 tipPos, Vector3 diveDir, float t01,
                                    float ageSec, float fadeAlpha, float pulse01,
                                    const VFX_MeteorDiveConeConfig *cfgPtr)
{
    VFX_MeteorDiveConeConfig cfg = cfgPtr ? *cfgPtr : VFX_MeteorDiveCone_DefaultConfig();
    t01 = Clamp(t01, 0.0f, 1.0f);
    fadeAlpha = Clamp(fadeAlpha, 0.0f, 1.0f);
    if (fadeAlpha <= 0.004f) return;

    Vector3 fwd = (Vector3LengthSqr(diveDir) > 1e-6f)
        ? Vector3Normalize(diveDir)
        : (Vector3){ 0.0f, -1.0f, 0.0f };
    Vector3 backAxis = Vector3Negate(fwd);

    // Singularity-free orthonormal basis perpendicular to arbitrary 3D dive axis
    Vector3 ref = (fabsf(fwd.y) > 0.90f)
        ? (Vector3){ 1.0f, 0.0f, 0.0f }
        : (Vector3){ 0.0f, 1.0f, 0.0f };
    Vector3 rightAxis = Vector3Normalize(Vector3CrossProduct(ref, fwd));
    Vector3 upAxis    = Vector3Normalize(Vector3CrossProduct(fwd, rightAxis));

    // Xích Dương Lưu Tinh palette (charred-obsidian shadow + vermilion body + solar gold core)
    Vector3 shadowCol = { 0.052f, 0.015f, 0.012f };
    Vector3 bodyCol   = { 0.880f, 0.240f, 0.065f };
    Vector3 glowCol   = { 1.000f, 0.840f, 0.420f };
    if (cfg.material != VC_MAT_FIRE && (unsigned int)cfg.material < VC_MAT_COUNT) {
        const VFX_ElementMaterial *m = VFX_Material(cfg.material);
        Vector4 b = ColorNormalize(m->body);
        Vector4 g = ColorNormalize(m->glow);
        shadowCol = (Vector3){ b.x * 0.20f, b.y * 0.20f, b.z * 0.20f };
        bodyCol   = (Vector3){ b.x * 0.90f, b.y * 0.90f, b.z * 0.90f };
        glowCol   = (Vector3){ g.x, g.y, g.z };
    }

    float pulse = Clamp(cfg.pulseBoost + pulse01, 0.0f, 1.4f);
    float lenM  = fmaxf(cfg.length, 0.5f);
    float radM  = fmaxf(cfg.radius, 0.2f) * (1.0f + 0.14f * pulse);

    bool hasShader = MeteorDive_EnsureShader();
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
            SkillManager_BeginShader(s_meteorDiveShader.shader);
            float sh[3] = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3] = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3] = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, cfg.swirlSpeed, pulse };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, 0.0f };
            float rnd[4] = { (float)pass, fadeAlpha, 0.0f, 0.0f };
            if (s_meteorDiveShader.shadowColorLoc >= 0) SetShaderValue(s_meteorDiveShader.shader, s_meteorDiveShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_meteorDiveShader.bodyColorLoc >= 0)   SetShaderValue(s_meteorDiveShader.shader, s_meteorDiveShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_meteorDiveShader.glowColorLoc >= 0)   SetShaderValue(s_meteorDiveShader.shader, s_meteorDiveShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_meteorDiveShader.motionLoc >= 0)      SetShaderValue(s_meteorDiveShader.shader, s_meteorDiveShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_meteorDiveShader.paramsLoc >= 0)      SetShaderValue(s_meteorDiveShader.shader, s_meteorDiveShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
            if (s_meteorDiveShader.renderLoc >= 0)      SetShaderValue(s_meteorDiveShader.shader, s_meteorDiveShader.renderLoc,      rnd, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);

        for (int ri = 0; ri < METEOR_DIVE_RINGS; ri++) {
            float s0 = (float)ri / (float)METEOR_DIVE_RINGS;
            float s1 = (float)(ri + 1) / (float)METEOR_DIVE_RINGS;

            // Paraboloid bow-shock profile: rounded blunt nose expanding smoothly into swept skirt
            float r0 = radM * powf(fmaxf(s0, 0.0001f), 0.56f);
            float r1 = radM * powf(fmaxf(s1, 0.0001f), 0.56f);
            if (ri == 0) r0 = 0.015f * radM;

            Vector3 c0Center = Vector3Add(tipPos, Vector3Scale(backAxis, s0 * lenM));
            Vector3 c1Center = Vector3Add(tipPos, Vector3Scale(backAxis, s1 * lenM));

            for (int si = 0; si < METEOR_DIVE_SLICES; si++) {
                float u0 = (float)si / (float)METEOR_DIVE_SLICES;
                float u1 = (float)(si + 1) / (float)METEOR_DIVE_SLICES;
                float a0 = u0 * (2.0f * PI);
                float a1 = u1 * (2.0f * PI);
                float ca0 = cosf(a0), sa0 = sinf(a0);
                float ca1 = cosf(a1), sa1 = sinf(a1);

                Vector3 dir0 = Vector3Add(Vector3Scale(rightAxis, ca0), Vector3Scale(upAxis, sa0));
                Vector3 dir1 = Vector3Add(Vector3Scale(rightAxis, ca1), Vector3Scale(upAxis, sa1));

                Vector3 p00 = Vector3Add(c0Center, Vector3Scale(dir0, r0));
                Vector3 p01 = Vector3Add(c0Center, Vector3Scale(dir1, r0));
                Vector3 p10 = Vector3Add(c1Center, Vector3Scale(dir0, r1));
                Vector3 p11 = Vector3Add(c1Center, Vector3Scale(dir1, r1));

                rlTexCoord2f(u0, s0); rlVertex3f(p00.x, p00.y, p00.z);
                rlTexCoord2f(u0, s1); rlVertex3f(p10.x, p10.y, p10.z);
                rlTexCoord2f(u1, s1); rlVertex3f(p11.x, p11.y, p11.z);

                rlTexCoord2f(u0, s0); rlVertex3f(p00.x, p00.y, p00.z);
                rlTexCoord2f(u1, s1); rlVertex3f(p11.x, p11.y, p11.z);
                rlTexCoord2f(u1, s0); rlVertex3f(p01.x, p01.y, p01.z);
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

void VFX_ComposeMeteorDiveConeEx(Vector3 tipPos, Vector3 diveDir, float t01,
                                 const VFX_MeteorDiveConeConfig *cfg)
{
    MeteorDive_DrawInternal(tipPos, diveDir, t01, t01 * 1.15f, 1.0f, 0.25f * sinf(t01 * 15.0f) * sinf(t01 * 15.0f), cfg);
}

void VFX_ComposeMeteorDiveCone(Vector3 tipPos, Vector3 diveDir, float radius, float t01)
{
    VFX_MeteorDiveConeConfig cfg = VFX_MeteorDiveCone_DefaultConfig();
    if (radius > 0.1f) cfg.radius = radius;
    VFX_ComposeMeteorDiveConeEx(tipPos, diveDir, t01, &cfg);
}

int VFX_MeteorDiveCone_SpawnEx(Vector3 tipPos, Vector3 diveDir,
                               const VFX_MeteorDiveConeConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        if (!s_meteorDives[i].active) { slot = i; break; }
        float t = s_meteorDives[i].duration > 0.0f ? (s_meteorDives[i].elapsed / s_meteorDives[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    VC_MeteorDiveInst *inst = &s_meteorDives[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active   = true;
    inst->id       = s_meteorDiveNextId++;
    inst->tipPos   = tipPos;
    inst->diveDir  = (Vector3LengthSqr(diveDir) > 1e-6f) ? Vector3Normalize(diveDir) : (Vector3){ 0.0f, -1.0f, 0.0f };
    inst->cfg      = cfgPtr ? *cfgPtr : VFX_MeteorDiveCone_DefaultConfig();
    inst->duration = duration > 0.08f ? duration : 0.65f;
    return inst->id;
}

void VFX_MeteorDiveCone_UpdateTransform(int handle, Vector3 tipPos, Vector3 diveDir)
{
    if (handle <= 0) return;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        if (s_meteorDives[i].active && s_meteorDives[i].id == handle) {
            s_meteorDives[i].tipPos = tipPos;
            if (Vector3LengthSqr(diveDir) > 1e-6f) {
                s_meteorDives[i].diveDir = Vector3Normalize(diveDir);
            }
            return;
        }
    }
}

void VFX_MeteorDiveCone_Pulse(int handle, float boost01)
{
    if (handle <= 0) return;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        if (s_meteorDives[i].active && s_meteorDives[i].id == handle) {
            float b = Clamp(boost01, 0.0f, 1.25f);
            if (b > s_meteorDives[i].pulse01) s_meteorDives[i].pulse01 = b;
            return;
        }
    }
}

void VFX_MeteorDiveCone_Stop(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        if (s_meteorDives[i].active && s_meteorDives[i].id == handle) {
            if (!s_meteorDives[i].stopping) {
                s_meteorDives[i].stopping  = true;
                s_meteorDives[i].fadeTimer = 0.16f;
            }
            return;
        }
    }
}

void VFX_MeteorDiveCone_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        if (s_meteorDives[i].active && s_meteorDives[i].id == handle) {
            s_meteorDives[i].active = false;
            return;
        }
    }
}

static void VC_MeteorDiveCone_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        VC_MeteorDiveInst *inst = &s_meteorDives[i];
        if (!inst->active) continue;
        inst->elapsed += dt;
        inst->pulse01 = fmaxf(0.0f, inst->pulse01 - dt * 5.2f);
        if (inst->stopping) {
            inst->fadeTimer -= dt;
            if (inst->fadeTimer <= 0.0f) inst->active = false;
        } else if (inst->elapsed >= inst->duration) {
            inst->active = false;
        }
    }
}

static void VC_MeteorDiveCone_Draw3D(Camera3D camera)
{
    (void)camera;
    for (int i = 0; i < METEOR_DIVE_MAX; i++) {
        VC_MeteorDiveInst *inst = &s_meteorDives[i];
        if (!inst->active) continue;
        float t01 = inst->duration > 0.0f ? Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f) : 1.0f;
        float fadeAlpha = inst->stopping ? Clamp(inst->fadeTimer / 0.16f, 0.0f, 1.0f) : 1.0f;
        MeteorDive_DrawInternal(inst->tipPos, inst->diveDir, t01, inst->elapsed, fadeAlpha, inst->pulse01, &inst->cfg);
    }
}
