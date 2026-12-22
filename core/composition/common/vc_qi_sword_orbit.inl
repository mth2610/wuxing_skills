// ── vc_qi_sword_orbit.inl ────────────────────────────────────────────────────
// Primary VFX: Phi Kiếm Quy Hoàn / Vạn Kiếm Quy Tông (Spinning Qi-Sword Return)
// Directly recreates wr8MJJUyttA (00:24.333–00:26.667):
//   - 7..12 translucent pure-qi Jian spirit swords materialize around the outer
//     ring and orbit continuously in inward-contracting spirals ("quay vòng vòng")
//   - Each sword trails a smooth curved glowing qi-ribbon comet tail + crackling
//     cyan VFX_LightningTrail + sparkling cyan energy motes
//   - Converges into the caster's center with a glowing azure absorption halo
// Pure 0-sampler analytical shader, premultiplied output, zero malloc/free.
// ─────────────────────────────────────────────────────────────────────────────

#define VC_QSO_MAX_INST    8
#define VC_QSO_MAX_SWORDS  12
#define VC_QSO_TAIL_SEGS   16

typedef struct {
    Vector3 body;
    Vector3 mid;
    Vector3 core;
    VC_MaterialId trailMat;
} QSO_Palette;

static const QSO_Palette k_qsoPalettes[VFX_QI_SWORD_ORBIT_PRESET_COUNT] = {
    [VFX_QI_SWORD_ORBIT_DOC_CO] = {
        {0.025f, 0.085f, 0.260f}, // Deep cobalt-indigo ink carrier
        {0.160f, 0.680f, 1.000f}, // Electric cyan-azure qi glow
        {0.920f, 0.985f, 1.000f}, // Blazing pure-white qi spine
        VC_MAT_ICE
    },
    [VFX_QI_SWORD_ORBIT_SOLAR] = {
        {0.190f, 0.048f, 0.020f},
        {1.000f, 0.450f, 0.080f},
        {1.000f, 0.950f, 0.650f},
        VC_MAT_FIRE
    },
    [VFX_QI_SWORD_ORBIT_JADE] = {
        {0.020f, 0.140f, 0.120f},
        {0.180f, 0.880f, 0.680f},
        {0.920f, 1.000f, 0.960f},
        VC_MAT_WOOD
    }
};

static const char *const k_qsoPresetNames[VFX_QI_SWORD_ORBIT_PRESET_COUNT] = {
    "DOC CO AZURE (KIM)",
    "SOLAR BLADE (HOA)",
    "JADE WIND (MOC)"
};

typedef struct {
    Shader shader;
    int pass, phase, body, mid, core;
} QSO_Shader;

static QSO_Shader s_qsoShader = {0};
static bool       s_qsoShaderTried = false;

static VFX_QiSwordOrbitConfig s_qsoLiveCfg;
static bool s_qsoLiveInit = false;

typedef struct {
    bool active;
    int id;
    Vector3 center;
    VFX_QiSwordOrbitConfig cfg;
    float elapsed, duration;
    bool convergedFlash;
    int lightningHandles[VC_QSO_MAX_SWORDS];
} QSO_Slot;

static QSO_Slot s_qsoPool[VC_QSO_MAX_INST];
static int      s_qsoNextId = 1;

static void QSO_InitShader(void)
{
    if (s_qsoShaderTried) return;
    s_qsoShaderTried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/qi_sword_orbit.vs",
                                           "core/shaders/qi_sword_orbit.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return;
    s_qsoShader = (QSO_Shader){
        .shader = sh,
        .pass   = GetShaderLocation(sh, "u_pass"),
        .phase  = GetShaderLocation(sh, "u_phase"),
        .body   = GetShaderLocation(sh, "u_body"),
        .mid    = GetShaderLocation(sh, "u_mid"),
        .core   = GetShaderLocation(sh, "u_core")
    };
}

static VFX_QiSwordOrbitPreset QSO_ValidPreset(VFX_QiSwordOrbitPreset p)
{
    return (unsigned int)p < VFX_QI_SWORD_ORBIT_PRESET_COUNT ? p : VFX_QI_SWORD_ORBIT_DOC_CO;
}

const char *VFX_QiSwordOrbitPreset_Name(VFX_QiSwordOrbitPreset preset)
{
    return k_qsoPresetNames[QSO_ValidPreset(preset)];
}

VFX_QiSwordOrbitConfig VFX_QiSwordOrbit_DefaultConfig(VFX_QiSwordOrbitPreset preset)
{
    return (VFX_QiSwordOrbitConfig){
        .preset          = QSO_ValidPreset(preset),
        .swordCount      = 9,
        .startRadius     = 4.85f,
        .endRadius       = 0.22f,
        .revolutions     = 2.15f,
        .swordLength     = 1.38f,
        .baseHeight      = 0.92f,
        .duration        = 1.35f,
        .intensity       = 1.25f,
        .bloomBoost      = 1.30f,
        .lightningTails  = true,
        .clockwise       = false,
        .seed            = 0.0f
    };
}

void VFX_QiSwordOrbit_ApplyPreset(VFX_QiSwordOrbitConfig *cfg, VFX_QiSwordOrbitPreset preset)
{
    if (cfg) cfg->preset = QSO_ValidPreset(preset);
}

VFX_QiSwordOrbitConfig *VFX_QiSwordOrbit_GetLiveConfig(void)
{
    if (!s_qsoLiveInit) {
        s_qsoLiveCfg = VFX_QiSwordOrbit_DefaultConfig(VFX_QI_SWORD_ORBIT_DOC_CO);
        s_qsoLiveInit = true;
    }
    return &s_qsoLiveCfg;
}

int VFX_QiSwordOrbit_GetParams(VFX_QiSwordOrbitConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Qi Sword Orbit", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->preset, .enumNames = k_qsoPresetNames,
        .enumCount = VFX_QI_SWORD_ORBIT_PRESET_COUNT,
        .minInt = 0, .maxInt = VFX_QI_SWORD_ORBIT_PRESET_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Swords", .group = "Swarm", .type = VFX_PARAM_INT,
        .valPtr = &cfg->swordCount, .minInt = 4, .maxInt = VC_QSO_MAX_SWORDS
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Start R", .group = "Spiral", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->startRadius, .minFloat = 1.5f, .maxFloat = 9.0f, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Revolutions", .group = "Spiral", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->revolutions, .minFloat = 0.5f, .maxFloat = 4.0f, .stepFloat = 0.15f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Sword Len", .group = "Swarm", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->swordLength, .minFloat = 0.6f, .maxFloat = 2.4f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->intensity, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    return n;
}

static void QSO_EvalSword(Vector3 center, const VFX_QiSwordOrbitConfig *cfg,
                          int idx, int count, float uRaw,
                          Vector3 *outPos, Vector3 *outVelDir)
{
    float u = Clamp(uRaw, 0.0f, 1.0f);
    float sgn = cfg->clockwise ? -1.0f : 1.0f;
    float baseAng = (2.0f * PI) * ((float)idx / (float)count) + cfg->seed * 1.7f;
    /* Angular velocity accelerates as radius shrinks (conservation of angular momentum!) */
    float spinProg = powf(u, 1.25f);
    float theta = baseAng + sgn * cfg->revolutions * (2.0f * PI) * spinProg;

    /* Smooth spiral contraction: hovers slightly outer at spawn, then pulls steadily inward */
    float rEase = powf(u, 1.15f);
    float rVar = 1.0f + 0.12f * sinf((float)idx * 2.3f + cfg->seed);
    float r = (cfg->startRadius * rVar) * (1.0f - rEase) + cfg->endRadius * rEase;

    /* Undulating altitude per sword that converges smoothly to caster chest height */
    float hSpread = (0.48f * sinf((float)idx * 1.9f + 0.5f) + 0.22f * sinf(u * 10.0f + (float)idx)) * (1.0f - rEase);
    float y = center.y + cfg->baseHeight + hSpread;
    if (y < center.y + 0.22f) y = center.y + 0.22f;

    Vector3 pos = { center.x + cosf(theta) * r, y, center.z + sinf(theta) * r };
    if (outPos) *outPos = pos;

    if (outVelDir) {
        float dt = 0.008f;
        float u2 = Clamp(u + dt, 0.0f, 1.0f);
        float u1 = Clamp(u - dt, 0.0f, 1.0f);
        Vector3 p1, p2;
        if (u2 > u1 + 1e-5f) {
            float sp1 = powf(u1, 1.25f), sp2 = powf(u2, 1.25f);
            float th1 = baseAng + sgn * cfg->revolutions * (2.0f * PI) * sp1;
            float th2 = baseAng + sgn * cfg->revolutions * (2.0f * PI) * sp2;
            float re1 = powf(u1, 1.15f), re2 = powf(u2, 1.15f);
            float r1 = (cfg->startRadius * rVar) * (1.0f - re1) + cfg->endRadius * re1;
            float r2 = (cfg->startRadius * rVar) * (1.0f - re2) + cfg->endRadius * re2;
            float h1 = (0.48f * sinf((float)idx * 1.9f + 0.5f) + 0.22f * sinf(u1 * 10.0f + (float)idx)) * (1.0f - re1);
            float h2 = (0.48f * sinf((float)idx * 1.9f + 0.5f) + 0.22f * sinf(u2 * 10.0f + (float)idx)) * (1.0f - re2);
            p1 = (Vector3){ center.x + cosf(th1) * r1, center.y + cfg->baseHeight + h1, center.z + sinf(th1) * r1 };
            p2 = (Vector3){ center.x + cosf(th2) * r2, center.y + cfg->baseHeight + h2, center.z + sinf(th2) * r2 };
            Vector3 d = Vector3Subtract(p2, p1);
            *outVelDir = Vector3LengthSqr(d) > 1e-6f ? Vector3Normalize(d) : (Vector3){ -sinf(theta) * sgn, 0.0f, cosf(theta) * sgn };
        } else {
            *outVelDir = (Vector3){ -sinf(theta) * sgn, 0.0f, cosf(theta) * sgn };
        }
    }
}

static void QSO_EmitTri(Vector3 a, Vector3 b, Vector3 c, Vector2 ua, Vector2 ub, Vector2 uc)
{
    rlTexCoord2f(ua.x, ua.y); rlVertex3f(a.x, a.y, a.z);
    rlTexCoord2f(ub.x, ub.y); rlVertex3f(b.x, b.y, b.z);
    rlTexCoord2f(uc.x, uc.y); rlVertex3f(c.x, c.y, c.z);
}

static void QSO_EmitSpiritJian(Vector3 pos, Vector3 fwd, float len, unsigned char alphaByte)
{
    Vector3 upRef = fabsf(fwd.y) < 0.92f ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 right = Vector3Normalize(Vector3CrossProduct(upRef, fwd));
    Vector3 up = Vector3CrossProduct(fwd, right);

    float halfW = len * 0.072f;
    float halfT = len * 0.026f;
    float guardW = len * 0.165f;

    Vector3 tip   = Vector3Add(pos, Vector3Scale(fwd,  len * 0.56f));
    Vector3 mid   = Vector3Add(pos, Vector3Scale(fwd,  len * 0.24f));
    Vector3 base  = Vector3Add(pos, Vector3Scale(fwd, -len * 0.24f));
    Vector3 pom   = Vector3Add(pos, Vector3Scale(fwd, -len * 0.44f));

    Vector3 mR = Vector3Add(mid, Vector3Scale(right,  halfW));
    Vector3 mL = Vector3Add(mid, Vector3Scale(right, -halfW));
    Vector3 mU = Vector3Add(mid, Vector3Scale(up,     halfT));
    Vector3 mD = Vector3Add(mid, Vector3Scale(up,    -halfT));

    Vector3 bR = Vector3Add(base, Vector3Scale(right,  halfW * 1.15f));
    Vector3 bL = Vector3Add(base, Vector3Scale(right, -halfW * 1.15f));
    Vector3 bU = Vector3Add(base, Vector3Scale(up,     halfT * 1.15f));
    Vector3 bD = Vector3Add(base, Vector3Scale(up,    -halfT * 1.15f));

    Vector3 gR = Vector3Add(base, Vector3Scale(right,  guardW));
    Vector3 gL = Vector3Add(base, Vector3Scale(right, -guardW));
    Vector3 gF = Vector3Add(base, Vector3Scale(fwd,    len * 0.06f));
    Vector3 gK = Vector3Add(base, Vector3Scale(fwd,   -len * 0.04f));

    rlColor4ub(255, 255, 255, alphaByte);
    rlNormal3f(0.0f, 1.0f, 0.0f);

    /* Blade tip (4 faceted diamond faces) */
    QSO_EmitTri(tip, mU, mR, (Vector2){0.5f, 1.0f}, (Vector2){0.5f, 0.72f}, (Vector2){1.0f, 0.72f});
    QSO_EmitTri(tip, mL, mU, (Vector2){0.5f, 1.0f}, (Vector2){0.0f, 0.72f}, (Vector2){0.5f, 0.72f});
    QSO_EmitTri(tip, mD, mL, (Vector2){0.5f, 1.0f}, (Vector2){0.5f, 0.72f}, (Vector2){0.0f, 0.72f});
    QSO_EmitTri(tip, mR, mD, (Vector2){0.5f, 1.0f}, (Vector2){1.0f, 0.72f}, (Vector2){0.5f, 0.72f});

    /* Main blade body (4 diamond faces) */
    QSO_EmitTri(mR, mU, bU, (Vector2){1.0f, 0.72f}, (Vector2){0.5f, 0.72f}, (Vector2){0.5f, 0.22f});
    QSO_EmitTri(mR, bU, bR, (Vector2){1.0f, 0.72f}, (Vector2){0.5f, 0.22f}, (Vector2){1.0f, 0.22f});
    QSO_EmitTri(mU, mL, bL, (Vector2){0.5f, 0.72f}, (Vector2){0.0f, 0.72f}, (Vector2){0.0f, 0.22f});
    QSO_EmitTri(mU, bL, bU, (Vector2){0.5f, 0.72f}, (Vector2){0.0f, 0.22f}, (Vector2){0.5f, 0.22f});
    QSO_EmitTri(mL, mD, bD, (Vector2){0.0f, 0.72f}, (Vector2){0.5f, 0.72f}, (Vector2){0.5f, 0.22f});
    QSO_EmitTri(mL, bD, bL, (Vector2){0.0f, 0.72f}, (Vector2){0.5f, 0.22f}, (Vector2){0.0f, 0.22f});
    QSO_EmitTri(mD, mR, bR, (Vector2){0.5f, 0.72f}, (Vector2){1.0f, 0.72f}, (Vector2){1.0f, 0.22f});
    QSO_EmitTri(mD, bR, bD, (Vector2){0.5f, 0.72f}, (Vector2){1.0f, 0.22f}, (Vector2){0.5f, 0.22f});

    /* Crossguard wings & grip */
    QSO_EmitTri(gL, gF, gR, (Vector2){0.0f, 0.22f}, (Vector2){0.5f, 0.30f}, (Vector2){1.0f, 0.22f});
    QSO_EmitTri(gL, gR, gK, (Vector2){0.0f, 0.22f}, (Vector2){1.0f, 0.22f}, (Vector2){0.5f, 0.14f});
    QSO_EmitTri(bR, bU, pom, (Vector2){0.9f, 0.22f}, (Vector2){0.5f, 0.22f}, (Vector2){0.5f, 0.0f});
    QSO_EmitTri(bU, bL, pom, (Vector2){0.5f, 0.22f}, (Vector2){0.1f, 0.22f}, (Vector2){0.5f, 0.0f});
    QSO_EmitTri(bL, bD, pom, (Vector2){0.1f, 0.22f}, (Vector2){0.5f, 0.22f}, (Vector2){0.5f, 0.0f});
    QSO_EmitTri(bD, bR, pom, (Vector2){0.5f, 0.22f}, (Vector2){0.9f, 0.22f}, (Vector2){0.5f, 0.0f});
}

void VFX_ComposeQiSwordOrbitEx(Vector3 center, float t01, const VFX_QiSwordOrbitConfig *cfgIn, Camera3D cam)
{
    if (!(t01 > 0.0f && t01 < 1.0f)) return;
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return;

    QSO_InitShader();
    if (s_qsoShader.shader.id == 0) return;

    VFX_QiSwordOrbitConfig cfg = cfgIn ? *cfgIn : VFX_QiSwordOrbit_DefaultConfig(VFX_QI_SWORD_ORBIT_DOC_CO);
    VFX_QiSwordOrbitPreset preset = QSO_ValidPreset(cfg.preset);
    const QSO_Palette *pal = &k_qsoPalettes[preset];
    int count = Clamp(cfg.swordCount > 0 ? cfg.swordCount : 9, 3, VC_QSO_MAX_SWORDS);
    if (!isfinite(cfg.startRadius) || cfg.startRadius < 0.5f) cfg.startRadius = 4.85f;
    if (!isfinite(cfg.endRadius) || cfg.endRadius < 0.05f)    cfg.endRadius = 0.22f;
    if (!isfinite(cfg.revolutions) || cfg.revolutions < 0.2f) cfg.revolutions = 2.15f;
    if (!isfinite(cfg.swordLength) || cfg.swordLength < 0.3f) cfg.swordLength = 1.38f;
    float dur = (isfinite(cfg.duration) && cfg.duration > 0.1f) ? cfg.duration : 1.35f;
    float intensity = Clamp(isfinite(cfg.intensity) ? cfg.intensity : 1.25f, 0.1f, 3.0f);
    float bloom = Clamp(isfinite(cfg.bloomBoost) ? cfg.bloomBoost : 1.30f, 0.1f, 3.0f);

    float phaseV[4] = { t01, t01 * dur, intensity, bloom };

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDisableBackfaceCulling();
    SkillManager_BeginShader(s_qsoShader.shader);
    if (s_qsoShader.phase >= 0) SetShaderValue(s_qsoShader.shader, s_qsoShader.phase, phaseV, SHADER_UNIFORM_VEC4);
    if (s_qsoShader.body >= 0)  SetShaderValue(s_qsoShader.shader, s_qsoShader.body,  &pal->body, SHADER_UNIFORM_VEC3);
    if (s_qsoShader.mid >= 0)   SetShaderValue(s_qsoShader.shader, s_qsoShader.mid,   &pal->mid, SHADER_UNIFORM_VEC3);
    if (s_qsoShader.core >= 0)  SetShaderValue(s_qsoShader.shader, s_qsoShader.core,  &pal->core, SHADER_UNIFORM_VEC3);
    rlSetTexture(0);

    /* Orbit flight window: t01 in [0.00..0.86] -> swords spiral cleanly into caster */
    float flightU = Clamp(t01 / 0.86f, 0.0f, 1.0f);
    float swordAlpha = Shockwave_Smooth01(t01 / 0.09f) * (1.0f - Shockwave_Smooth01((t01 - 0.78f) / 0.12f));

    if (swordAlpha > 0.004f) {
        /* Pass 1: Curved luminous spiral qi-ribbon comet tails behind every sword */
        int pass1 = 1;
        if (s_qsoShader.pass >= 0) SetShaderValue(s_qsoShader.shader, s_qsoShader.pass, &pass1, SHADER_UNIFORM_INT);
        rlBegin(RL_QUADS);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        float tailSpanU = 0.17f;
        float ribbonHalfW = cfg.swordLength * 0.14f;
        for (int k = 0; k < count; ++k) {
            float stagger = (float)(k % 3) * 0.025f;
            float uHead = Clamp((flightU - stagger) / (1.0f - stagger * 0.5f), 0.0f, 1.0f);
            if (uHead <= 0.01f) continue;
            unsigned char seedByte = (unsigned char)((k * 29) & 255);
            unsigned char aByte = (unsigned char)(Clamp(swordAlpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            Vector3 prevL = {0}, prevR = {0};
            float prevU = 0.0f;
            for (int s = 0; s <= VC_QSO_TAIL_SEGS; ++s) {
                float frac = (float)s / (float)VC_QSO_TAIL_SEGS;
                float uSample = fmaxf(0.0f, uHead - frac * tailSpanU);
                Vector3 sp, sv;
                QSO_EvalSword(center, &cfg, k, count, uSample, &sp, &sv);
                Vector3 toCam = Vector3Subtract(cam.position, sp);
                Vector3 side = Vector3CrossProduct(sv, toCam);
                side = Vector3LengthSqr(side) > 1e-5f ? Vector3Normalize(side) : (Vector3){ 0.0f, 1.0f, 0.0f };
                Vector3 pL = Vector3Add(sp, Vector3Scale(side, -ribbonHalfW));
                Vector3 pR = Vector3Add(sp, Vector3Scale(side,  ribbonHalfW));
                if (s > 0) {
                    rlCheckRenderBatchLimit(4);
                    rlColor4ub(seedByte, 0, 0, aByte);
                    rlTexCoord2f(prevU, 0.0f); rlVertex3f(prevL.x, prevL.y, prevL.z);
                    rlTexCoord2f(frac,  0.0f); rlVertex3f(pL.x, pL.y, pL.z);
                    rlTexCoord2f(frac,  1.0f); rlVertex3f(pR.x, pR.y, pR.z);
                    rlTexCoord2f(prevU, 1.0f); rlVertex3f(prevR.x, prevR.y, prevR.z);
                }
                prevL = pL; prevR = pR; prevU = frac;
            }
        }
        rlEnd();
        rlDrawRenderBatchActive();

        /* Pass 0: Sculpted translucent pure-qi Jian spirit swords */
        int pass0 = 0;
        if (s_qsoShader.pass >= 0) SetShaderValue(s_qsoShader.shader, s_qsoShader.pass, &pass0, SHADER_UNIFORM_INT);
        unsigned char saByte = (unsigned char)(Clamp(swordAlpha, 0.0f, 1.0f) * 255.0f + 0.5f);
        rlBegin(RL_TRIANGLES);
        for (int k = 0; k < count; ++k) {
            float stagger = (float)(k % 3) * 0.025f;
            float uHead = Clamp((flightU - stagger) / (1.0f - stagger * 0.5f), 0.0f, 1.0f);
            if (uHead <= 0.01f) continue;
            Vector3 sp, sv;
            QSO_EvalSword(center, &cfg, k, count, uHead, &sp, &sv);
            float scaleF = 0.72f + 0.28f * Shockwave_Smooth01(uHead / 0.14f);
            rlCheckRenderBatchLimit(18 * 3);
            QSO_EmitSpiritJian(sp, sv, cfg.swordLength * scaleF, saByte);
        }
        rlEnd();
        rlDrawRenderBatchActive();
    }

    /* Pass 2: Convergence absorption aura bloom right at caster center (t01 = 0.76..1.00) */
    if (t01 >= 0.74f) {
        float cU = Clamp((t01 - 0.74f) / 0.26f, 0.0f, 1.0f);
        float cAlpha = Shockwave_Smooth01(cU / 0.24f) * (1.0f - Shockwave_Smooth01((cU - 0.38f) / 0.62f));
        if (cAlpha > 0.004f) {
            int pass2 = 2;
            if (s_qsoShader.pass >= 0) SetShaderValue(s_qsoShader.shader, s_qsoShader.pass, &pass2, SHADER_UNIFORM_INT);
            float haloR = 0.75f + 1.85f * (1.0f - (1.0f - cU) * (1.0f - cU));
            Vector3 hc = { center.x, center.y + 0.12f, center.z };
            unsigned char caByte = (unsigned char)(Clamp(cAlpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            rlBegin(RL_QUADS);
            rlColor4ub(255, 255, 255, caByte);
            rlNormal3f(0.0f, 1.0f, 0.0f);
            rlTexCoord2f(0.0f, 0.0f); rlVertex3f(hc.x - haloR, hc.y, hc.z - haloR);
            rlTexCoord2f(1.0f, 0.0f); rlVertex3f(hc.x + haloR, hc.y, hc.z - haloR);
            rlTexCoord2f(1.0f, 1.0f); rlVertex3f(hc.x + haloR, hc.y, hc.z + haloR);
            rlTexCoord2f(0.0f, 1.0f); rlVertex3f(hc.x - haloR, hc.y, hc.z + haloR);
            /* Camera-facing upright absorption glow sphere */
            Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
            Vector3 camR = Vector3Normalize(Vector3CrossProduct(camFwd, cam.up));
            Vector3 camU = Vector3CrossProduct(camR, camFwd);
            Vector3 sc = { center.x, center.y + cfg.baseHeight, center.z };
            float sr = haloR * 0.72f;
            Vector3 p0 = Vector3Add(sc, Vector3Add(Vector3Scale(camR, -sr), Vector3Scale(camU, -sr)));
            Vector3 p1 = Vector3Add(sc, Vector3Add(Vector3Scale(camR,  sr), Vector3Scale(camU, -sr)));
            Vector3 p2 = Vector3Add(sc, Vector3Add(Vector3Scale(camR,  sr), Vector3Scale(camU,  sr)));
            Vector3 p3 = Vector3Add(sc, Vector3Add(Vector3Scale(camR, -sr), Vector3Scale(camU,  sr)));
            rlTexCoord2f(0.0f, 0.0f); rlVertex3f(p0.x, p0.y, p0.z);
            rlTexCoord2f(1.0f, 0.0f); rlVertex3f(p1.x, p1.y, p1.z);
            rlTexCoord2f(1.0f, 1.0f); rlVertex3f(p2.x, p2.y, p2.z);
            rlTexCoord2f(0.0f, 1.0f); rlVertex3f(p3.x, p3.y, p3.z);
            rlEnd();
            rlDrawRenderBatchActive();
        }
    }

    SkillManager_EndShader();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

static void QSO_StopTrails(QSO_Slot *s)
{
    if (!s) return;
    for (int k = 0; k < VC_QSO_MAX_SWORDS; ++k) {
        if (s->lightningHandles[k] > 0) {
            VFX_LightningTrail_Stop(s->lightningHandles[k]);
            s->lightningHandles[k] = 0;
        }
    }
}

int VFX_QiSwordOrbit_SpawnEx(Vector3 center, const VFX_QiSwordOrbitConfig *cfgIn)
{
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return 0;
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < VC_QSO_MAX_INST; ++i) {
        if (!s_qsoPool[i].active) { slot = i; break; }
        float p = s_qsoPool[i].duration > 0.0f ? s_qsoPool[i].elapsed / s_qsoPool[i].duration : 1.0f;
        if (p > oldest) { oldest = p; slot = i; }
    }
    if (s_qsoPool[slot].active) QSO_StopTrails(&s_qsoPool[slot]);

    VFX_QiSwordOrbitConfig cfg = cfgIn ? *cfgIn : VFX_QiSwordOrbit_DefaultConfig(VFX_QI_SWORD_ORBIT_DOC_CO);
    int count = Clamp(cfg.swordCount > 0 ? cfg.swordCount : 9, 3, VC_QSO_MAX_SWORDS);
    cfg.swordCount = count;
    float dur = (isfinite(cfg.duration) && cfg.duration > 0.1f) ? cfg.duration : 1.35f;
    int id = s_qsoNextId++;
    if (s_qsoNextId <= 0) s_qsoNextId = 1;

    QSO_Slot *s = &s_qsoPool[slot];
    memset(s, 0, sizeof(*s));
    s->active = true;
    s->id = id;
    s->center = center;
    s->cfg = cfg;
    s->duration = dur;

    if (cfg.lightningTails) {
        const QSO_Palette *pal = &k_qsoPalettes[QSO_ValidPreset(cfg.preset)];
        VFX_LightningTrailConfig lt = VFX_LightningTrail_DefaultConfig();
        lt.material = pal->trailMat;
        lt.width = 0.042f;
        lt.pointLifetime = 0.24f;
        lt.jaggedness = 0.11f;
        lt.coreEmission = 3.8f;
        lt.haloEmission = 0.42f;
        lt.flickerInterval = 0.055f;
        /* Attach crackling electric qi trails to alternating swords (keeps pool clean) */
        for (int k = 0; k < count; k += 2) {
            Vector3 p0;
            QSO_EvalSword(center, &cfg, k, count, 0.0f, &p0, NULL);
            lt.seed = (unsigned int)(id * 97 + k * 31 + 7);
            s->lightningHandles[k] = VFX_LightningTrail_Spawn(p0, &lt);
        }
    }
    return id;
}

int VFX_QiSwordOrbit_Spawn(Vector3 center, VFX_QiSwordOrbitPreset preset,
                           int swordCount, float startRadius, float duration)
{
    VFX_QiSwordOrbitConfig cfg = VFX_QiSwordOrbit_DefaultConfig(preset);
    cfg.swordCount = swordCount;
    cfg.startRadius = startRadius;
    cfg.duration = duration;
    return VFX_QiSwordOrbit_SpawnEx(center, &cfg);
}

void VFX_QiSwordOrbit_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_QSO_MAX_INST; ++i) {
        if (s_qsoPool[i].active && s_qsoPool[i].id == handle) {
            QSO_StopTrails(&s_qsoPool[i]);
            s_qsoPool[i].active = false;
            return;
        }
    }
}

static void VC_QiSwordOrbit_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < VC_QSO_MAX_INST; ++i) {
        QSO_Slot *s = &s_qsoPool[i];
        if (!s->active) continue;
        s->elapsed += dt;
        float t01 = Clamp(s->elapsed / s->duration, 0.0f, 1.0f);
        float flightU = Clamp(t01 / 0.86f, 0.0f, 1.0f);
        for (int k = 0; k < s->cfg.swordCount; ++k) {
            if (s->lightningHandles[k] <= 0) continue;
            if (t01 >= 0.85f) {
                VFX_LightningTrail_Stop(s->lightningHandles[k]);
                s->lightningHandles[k] = 0;
            } else {
                float stagger = (float)(k % 3) * 0.025f;
                float uHead = Clamp((flightU - stagger) / (1.0f - stagger * 0.5f), 0.0f, 1.0f);
                Vector3 sp;
                QSO_EvalSword(s->center, &s->cfg, k, s->cfg.swordCount, uHead, &sp, NULL);
                VFX_LightningTrail_SetHead(s->lightningHandles[k], sp);
            }
        }
        if (!s->convergedFlash && t01 >= 0.82f) {
            s->convergedFlash = true;
            Vector3 chest = { s->center.x, s->center.y + s->cfg.baseHeight, s->center.z };
            VFX_OpticalFlareConfig fl = VFX_OpticalFlare_DefaultConfig();
            fl.variant = VFX_OPTICAL_FLARE_FLASH_CLASH;
            fl.starRadius = 0.95f;
            fl.intensity = 1.10f;
            VFX_OpticalFlare_Spawn(chest, &fl, 0.24f);
        }
        if (s->elapsed >= s->duration) {
            QSO_StopTrails(s);
            s->active = false;
        }
    }
}

static void VC_QiSwordOrbit_Draw3D(Camera3D cam)
{
    for (int i = 0; i < VC_QSO_MAX_INST; ++i) {
        const QSO_Slot *s = &s_qsoPool[i];
        if (!s->active) continue;
        float t01 = Clamp(s->elapsed / s->duration, 0.001f, 0.999f);
        VFX_ComposeQiSwordOrbitEx(s->center, t01, &s->cfg, cam);
    }
}
