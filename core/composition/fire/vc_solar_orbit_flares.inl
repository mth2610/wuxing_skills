// ── Fire Primary: Gyroscopic Orbiting Solar-Flare Satellites (VFX_SolarOrbitFlares) ──
// Zero-dome defensive guard (Move 6: Xích Viêm Hộ Tâm Chưởng): 3 high-speed
// charred-core fiery comet satellites whipping on 3 tilted orbital planes around
// the caster, leaving razor-crisp curved plasma-soot ribbons.

#define SOLAR_ORBIT_MAX      6
#define SOLAR_ORBIT_COUNT    3
#define SOLAR_ORBIT_SEGMENTS 22

typedef struct {
    bool active;
    int id;
    Vector3 center;
    VFX_SolarOrbitFlaresConfig cfg;
    float elapsed;
    float duration;
    float interceptBoost;
    bool stopping;
    float fadeTimer;
} VC_SolarOrbitInst;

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
} VC_SolarOrbitShader;

static VC_SolarOrbitInst s_solarOrbits[SOLAR_ORBIT_MAX] = {0};
static VC_SolarOrbitShader s_solarOrbitShader = {0};
static VFX_SolarOrbitFlaresConfig s_liveSolarOrbitCfg;
static bool s_liveSolarOrbitInit = false;
static int s_solarOrbitNextId = 1;

static bool SolarOrbit_EnsureShader(void)
{
    if (s_solarOrbitShader.attempted) return s_solarOrbitShader.loaded;
    s_solarOrbitShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/solar_orbit_flares.vs", "core/shaders/solar_orbit_flares.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_solarOrbitShader.shader         = sh;
    s_solarOrbitShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_solarOrbitShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_solarOrbitShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_solarOrbitShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_solarOrbitShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_solarOrbitShader.renderLoc      = GetShaderLocation(sh, "u_render");
    s_solarOrbitShader.loaded         = true;
    return true;
}

VFX_SolarOrbitFlaresConfig VFX_SolarOrbitFlares_DefaultConfig(void)
{
    return (VFX_SolarOrbitFlaresConfig){
        .radius       = 0.98f,
        .ribbonWidth  = 0.24f,
        .orbitSpeed   = 5.4f,
        .arcSpanDeg   = 115.0f,
        .density      = 1.24f,
        .emissionGain = 2.80f,
        .seed         = 3.41f
    };
}

VFX_SolarOrbitFlaresConfig *VFX_SolarOrbitFlares_GetLiveConfig(void)
{
    if (!s_liveSolarOrbitInit) {
        s_liveSolarOrbitCfg = VFX_SolarOrbitFlares_DefaultConfig();
        s_liveSolarOrbitInit = true;
    }
    return &s_liveSolarOrbitCfg;
}

int VFX_SolarOrbitFlares_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_SolarOrbitFlaresConfig *c = (VFX_SolarOrbitFlaresConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Solar Orbit Flares", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->radius, .minFloat = 0.5f, .maxFloat = 2.2f, .stepFloat = 0.05f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Ribbon Width", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->ribbonWidth, .minFloat = 0.08f, .maxFloat = 0.55f, .stepFloat = 0.02f
    };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){
        .name = "Orbit Speed", .group = "Motion", .type = VFX_PARAM_FLOAT,
        .valPtr = &c->orbitSpeed, .minFloat = 1.0f, .maxFloat = 12.0f, .stepFloat = 0.25f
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

static Vector3 SolarOrbit_EvalPoint(Vector3 center, int idx, float angleRad, float radius)
{
    static const float kTilts[SOLAR_ORBIT_COUNT] = { 24.0f * DEG2RAD, -22.0f * DEG2RAD, 14.0f * DEG2RAD };
    static const float kPrecs[SOLAR_ORBIT_COUNT] = { 0.0f, 2.094395f, 4.18879f };
    static const float kYOffs[SOLAR_ORBIT_COUNT] = { 0.14f, -0.06f, 0.30f };

    float ca = cosf(angleRad), sa = sinf(angleRad);
    float ct = cosf(kTilts[idx]), st = sinf(kTilts[idx]);
    /* Local tilted orbit ring */
    Vector3 p = { ca * radius, sa * radius * st, sa * radius * ct };
    /* Rotate ring plane around Y by precession angle */
    float cp = cosf(kPrecs[idx]), sp = sinf(kPrecs[idx]);
    return (Vector3){
        center.x + p.x * cp - p.z * sp,
        center.y + p.y + kYOffs[idx],
        center.z + p.x * sp + p.z * cp
    };
}

static void SolarOrbit_DrawInternal(Vector3 center, float t01, float ageSec,
                                    float fadeAlpha, float boost01, Camera3D cam,
                                    const VFX_SolarOrbitFlaresConfig *cfgPtr)
{
    VFX_SolarOrbitFlaresConfig cfg = cfgPtr ? *cfgPtr : VFX_SolarOrbitFlares_DefaultConfig();
    t01 = Clamp(t01, 0.0f, 1.0f);
    fadeAlpha = Clamp(fadeAlpha, 0.0f, 1.0f);
    if (fadeAlpha <= 0.004f) return;

    float rad    = fmaxf(cfg.radius, 0.4f) * (1.0f + 0.18f * boost01);
    float halfW  = fmaxf(cfg.ribbonWidth, 0.06f) * 0.5f * (1.0f + 0.25f * boost01);
    float span   = Clamp(cfg.arcSpanDeg, 40.0f, 180.0f) * DEG2RAD;
    float baseA  = ageSec * cfg.orbitSpeed;

    Vector3 shadowCol = { 0.045f, 0.014f, 0.012f };
    Vector3 bodyCol   = { 0.880f, 0.240f, 0.065f };
    Vector3 glowCol   = { 1.000f, 0.860f, 0.440f };

    bool hasShader = SolarOrbit_EnsureShader();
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
            SkillManager_BeginShader(s_solarOrbitShader.shader);
            float sh[3] = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3] = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3] = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, boost01, 0.0f };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, 0.0f };
            float rnd[4] = { (float)pass, fadeAlpha, 0.0f, 0.0f };
            if (s_solarOrbitShader.shadowColorLoc >= 0) SetShaderValue(s_solarOrbitShader.shader, s_solarOrbitShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_solarOrbitShader.bodyColorLoc >= 0)   SetShaderValue(s_solarOrbitShader.shader, s_solarOrbitShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_solarOrbitShader.glowColorLoc >= 0)   SetShaderValue(s_solarOrbitShader.shader, s_solarOrbitShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_solarOrbitShader.motionLoc >= 0)      SetShaderValue(s_solarOrbitShader.shader, s_solarOrbitShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_solarOrbitShader.paramsLoc >= 0)      SetShaderValue(s_solarOrbitShader.shader, s_solarOrbitShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
            if (s_solarOrbitShader.renderLoc >= 0)      SetShaderValue(s_solarOrbitShader.shader, s_solarOrbitShader.renderLoc,      rnd, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);

        for (int oi = 0; oi < SOLAR_ORBIT_COUNT; oi++) {
            float headA = baseA + (float)oi * (2.0f * PI / 3.0f);
            Vector3 pts[SOLAR_ORBIT_SEGMENTS + 1];
            for (int k = 0; k <= SOLAR_ORBIT_SEGMENTS; k++) {
                float s = (float)k / (float)SOLAR_ORBIT_SEGMENTS;
                pts[k] = SolarOrbit_EvalPoint(center, oi, headA - s * span, rad);
            }
            for (int k = 0; k < SOLAR_ORBIT_SEGMENTS; k++) {
                float s0 = (float)k / (float)SOLAR_ORBIT_SEGMENTS;
                float s1 = (float)(k + 1) / (float)SOLAR_ORBIT_SEGMENTS;
                Vector3 p0 = pts[k];
                Vector3 p1 = pts[k + 1];
                Vector3 tan0 = Vector3Subtract(p0, p1);
                if (Vector3LengthSqr(tan0) < 1e-6f) tan0 = (Vector3){ 1.0f, 0.0f, 0.0f };
                else tan0 = Vector3Normalize(tan0);

                Vector3 toCam = Vector3Subtract(cam.position, p0);
                if (Vector3LengthSqr(toCam) < 1e-5f) toCam = (Vector3){ 0.0f, 1.0f, 0.0f };
                else toCam = Vector3Normalize(toCam);

                Vector3 side = Vector3CrossProduct(tan0, toCam);
                if (Vector3LengthSqr(side) < 1e-5f) side = (Vector3){ 0.0f, 1.0f, 0.0f };
                else side = Vector3Normalize(side);

                Vector3 off0 = Vector3Scale(side, halfW * (1.0f - 0.35f * s0));
                Vector3 off1 = Vector3Scale(side, halfW * (1.0f - 0.35f * s1));

                Vector3 a = Vector3Add(p0, off0);
                Vector3 b = Vector3Subtract(p0, off0);
                Vector3 c = Vector3Add(p1, off1);
                Vector3 d = Vector3Subtract(p1, off1);

                rlTexCoord2f(s0, 0.0f); rlVertex3f(a.x, a.y, a.z);
                rlTexCoord2f(s1, 0.0f); rlVertex3f(c.x, c.y, c.z);
                rlTexCoord2f(s1, 1.0f); rlVertex3f(d.x, d.y, d.z);

                rlTexCoord2f(s0, 0.0f); rlVertex3f(a.x, a.y, a.z);
                rlTexCoord2f(s1, 1.0f); rlVertex3f(d.x, d.y, d.z);
                rlTexCoord2f(s0, 1.0f); rlVertex3f(b.x, b.y, b.z);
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

void VFX_ComposeSolarOrbitFlaresEx(Vector3 center, float t01, const VFX_SolarOrbitFlaresConfig *cfg)
{
    SolarOrbit_DrawInternal(center, t01, t01 * 2.2f, 1.0f, 0.0f, camera, cfg);
}

void VFX_ComposeSolarOrbitFlares(Vector3 center, float radius, float t01)
{
    VFX_SolarOrbitFlaresConfig cfg = VFX_SolarOrbitFlares_DefaultConfig();
    if (radius > 0.3f) cfg.radius = radius;
    VFX_ComposeSolarOrbitFlaresEx(center, t01, &cfg);
}

int VFX_SolarOrbitFlares_SpawnEx(Vector3 center, const VFX_SolarOrbitFlaresConfig *cfgPtr, float duration)
{
    int slot = -1;
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        if (!s_solarOrbits[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    VC_SolarOrbitInst *inst = &s_solarOrbits[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active   = true;
    inst->id       = s_solarOrbitNextId++;
    inst->center   = center;
    inst->cfg      = cfgPtr ? *cfgPtr : VFX_SolarOrbitFlares_DefaultConfig();
    inst->duration = duration > 0.2f ? duration : 3.5f;
    return inst->id;
}

void VFX_SolarOrbitFlares_SetCenter(int handle, Vector3 center)
{
    if (handle <= 0) return;
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        if (s_solarOrbits[i].active && s_solarOrbits[i].id == handle) {
            s_solarOrbits[i].center = center;
            return;
        }
    }
}

void VFX_SolarOrbitFlares_TriggerIntercept(int handle, Vector3 hitPos)
{
    if (handle <= 0) return;
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        if (s_solarOrbits[i].active && s_solarOrbits[i].id == handle) {
            s_solarOrbits[i].interceptBoost = 1.2f;
            Vector3 n = Vector3Subtract(hitPos, s_solarOrbits[i].center);
            VFX_ComposeDeflectFlash(hitPos, n, VC_MAT_FIRE, 1.15f);
            VFX_ComposeEmberBurst(hitPos, n, VC_MAT_FIRE, 0.95f, 0.95f);
            return;
        }
    }
}

void VFX_SolarOrbitFlares_Stop(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        if (s_solarOrbits[i].active && s_solarOrbits[i].id == handle) {
            if (!s_solarOrbits[i].stopping) {
                s_solarOrbits[i].stopping  = true;
                s_solarOrbits[i].fadeTimer = 0.22f;
            }
            return;
        }
    }
}

void VFX_SolarOrbitFlares_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        if (s_solarOrbits[i].active && s_solarOrbits[i].id == handle) {
            s_solarOrbits[i].active = false;
            return;
        }
    }
}

static void VC_SolarOrbitFlares_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        VC_SolarOrbitInst *inst = &s_solarOrbits[i];
        if (!inst->active) continue;
        inst->elapsed += dt;
        inst->interceptBoost = fmaxf(0.0f, inst->interceptBoost - dt * 4.0f);
        if (inst->stopping) {
            inst->fadeTimer -= dt;
            if (inst->fadeTimer <= 0.0f) inst->active = false;
        } else if (inst->elapsed >= inst->duration) {
            inst->active = false;
        }
    }
}

static void VC_SolarOrbitFlares_Draw3D(Camera3D camera)
{
    for (int i = 0; i < SOLAR_ORBIT_MAX; i++) {
        VC_SolarOrbitInst *inst = &s_solarOrbits[i];
        if (!inst->active) continue;
        float t01 = inst->duration > 0.0f ? Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f) : 1.0f;
        float fadeAlpha = inst->stopping ? Clamp(inst->fadeTimer / 0.22f, 0.0f, 1.0f) : 1.0f;
        SolarOrbit_DrawInternal(inst->center, t01, inst->elapsed, fadeAlpha, inst->interceptBoost, camera, &inst->cfg);
    }
}
