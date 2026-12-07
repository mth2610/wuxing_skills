// ── Wood Primary: Pooled Multi-Instance True 3D Directional Phantom Toxic Skull ──
// Procedural 3D sculpted skull mesh (cranium dome, pinched temples, flared cheekbones,
// overhanging brow, recessed 3D eye sockets, projecting fanged maxilla, hinged roaring
// lower mandible, trailing rear smoke wake, and dual streaming orbital soul-flames)
// oriented strictly in world space along cast->aim (zero camera billboarding).
// Dual-pass BODY + EMISSION, pool of 10 slots, zero heap allocations.

#define VENOM_SKULL_MAX_INST  10
#define VENOM_SKULL_U_SEGS    28
#define VENOM_SKULL_V_SEGS    18
#define VENOM_SKULL_JAW_U     14
#define VENOM_SKULL_JAW_V     6
#define VENOM_SKULL_FLAME_SEG 8

typedef struct {
    bool active;
    Vector3 origin;
    Vector3 dir;
    VFX_VenomSkullConfig cfg;
    float elapsed;
    float duration;
} VC_VenomSkullInst;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int glowColorLoc;
    int motionLoc;
    int paramsLoc;
    bool attempted;
    bool loaded;
} VC_VenomSkullShader;

static VC_VenomSkullInst s_venomSkulls[VENOM_SKULL_MAX_INST] = {0};
static VC_VenomSkullShader s_venomSkullShader = {0};
static VFX_VenomSkullConfig s_liveVenomSkullCfg;
static bool s_liveVenomSkullInit = false;

static const char *const s_venomSkullModeNames[2] = {
    "Lunge",
    "Rising"
};

static float VenomSkull_Smoothstep(float e0, float e1, float x)
{
    float t = Clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static bool VenomSkull_EnsureShader(void)
{
    if (s_venomSkullShader.attempted) return s_venomSkullShader.loaded;
    s_venomSkullShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/venom_skull.vs", "core/shaders/venom_skull.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_venomSkullShader.shader = sh;
    s_venomSkullShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_venomSkullShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_venomSkullShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_venomSkullShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_venomSkullShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_venomSkullShader.loaded = true;
    return true;
}

VFX_VenomSkullConfig VFX_VenomSkull_DefaultConfig(void)
{
    return (VFX_VenomSkullConfig){
        .mode = VFX_VENOM_SKULL_RISING,
        .radius = 1.02f,
        .travelDist = 0.80f,
        .domeDepth = 0.28f,
        .density = 1.18f,
        .emissionGain = 2.40f,
        .smokeSpeed = 1.15f,
        .seed = 2.73f
    };
}

VFX_VenomSkullConfig *VFX_VenomSkull_GetLiveConfig(void)
{
    if (!s_liveVenomSkullInit) {
        s_liveVenomSkullCfg = VFX_VenomSkull_DefaultConfig();
        s_liveVenomSkullInit = true;
    }
    return &s_liveVenomSkullCfg;
}

int VFX_VenomSkull_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_VenomSkullConfig *c = (VFX_VenomSkullConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Mode", .group = "Skull", .type = VFX_PARAM_ENUM,
            .valPtr = &c->mode, .minInt = 0, .maxInt = 1,
            .enumNames = s_venomSkullModeNames, .enumCount = 2
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Skull", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.35f, .maxFloat = 2.8f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Travel/Rise", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->travelDist, .minFloat = 0.0f, .maxFloat = 3.5f, .stepFloat = 0.05f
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

/* Sculpt normalized 3D skull cranium + projecting maxilla + trailing smoke tail
 * from unit sphere direction (sx, sy, sz). Local +Z = face/aim, +Y = top, +X = right. */
static Vector3 VenomSkull_EvalCraniumLocal(float sx, float sy, float sz, float ageSec, float seed)
{
    float ax = fabsf(sx);
    float x = sx * 0.60f;
    float y = sy * 0.66f;
    float z = sz * 0.72f;

    /* Broad upper cranium dome */
    float domeW = VenomSkull_Smoothstep(0.02f, 0.72f, sy);
    x *= 1.0f + 0.14f * domeW;
    y += 0.08f * domeW;

    /* Pinched temples (creates iconic skull hourglass silhouette from top & side) */
    float templeW = VenomSkull_Smoothstep(0.42f, 0.82f, ax)
                  * VenomSkull_Smoothstep(-0.18f, 0.06f, sy)
                  * (1.0f - VenomSkull_Smoothstep(0.32f, 0.58f, sy))
                  * VenomSkull_Smoothstep(-0.22f, 0.14f, sz)
                  * (1.0f - VenomSkull_Smoothstep(0.42f, 0.68f, sz));
    x -= (sx >= 0.0f ? 1.0f : -1.0f) * 0.13f * templeW;

    /* Overhanging angry brow ridge slanted down toward nasal bridge */
    float browSlantY = 0.24f + 0.12f * ax;
    float browW = expf(-powf((sy - browSlantY) / 0.14f, 2.0f))
                * VenomSkull_Smoothstep(0.28f, 0.62f, sz)
                * (1.0f - VenomSkull_Smoothstep(0.65f, 0.92f, ax));
    z += 0.17f * browW;
    y += 0.04f * browW;

    /* Physically recessed 3D eye sockets */
    float dxE = (ax - 0.38f) / 0.24f;
    float dyE = (sy - 0.12f) / 0.19f;
    float eyeW = expf(-(dxE * dxE + dyE * dyE)) * VenomSkull_Smoothstep(0.38f, 0.68f, sz);
    z -= 0.23f * eyeW;

    /* Flared cheekbones (zygomatic arches) */
    float dxC = (ax - 0.68f) / 0.28f;
    float dyC = (sy + 0.18f) / 0.20f;
    float cheekW = expf(-(dxC * dxC + dyC * dyC)) * VenomSkull_Smoothstep(0.10f, 0.55f, sz);
    x += (sx >= 0.0f ? 1.0f : -1.0f) * 0.14f * cheekW;
    z += 0.11f * cheekW;

    /* Projecting upper jaw / maxilla & sharp canine fangs */
    float jawW = VenomSkull_Smoothstep(-0.08f, -0.34f, sy)
               * (1.0f - VenomSkull_Smoothstep(-0.62f, -0.90f, sy))
               * VenomSkull_Smoothstep(0.16f, 0.52f, sz);
    z += 0.24f * jawW * (1.0f - 0.55f * ax);
    x *= 1.0f - 0.28f * jawW;

    /* Recessed nasal cavity */
    float dxN = ax / 0.15f;
    float dyN = (sy + 0.16f) / 0.16f;
    float noseW = expf(-(dxN * dxN + dyN * dyN)) * VenomSkull_Smoothstep(0.55f, 0.80f, sz);
    z -= 0.11f * noseW;

    /* Subtle canine fang protrusion at lower front maxilla */
    float dxF = (ax - 0.24f) / 0.09f;
    float dyF = (sy + 0.56f) / 0.14f;
    float fangW = expf(-(dxF * dxF + dyF * dyF)) * VenomSkull_Smoothstep(0.45f, 0.72f, sz);
    y -= 0.10f * fangW;
    z += 0.05f * fangW;

    /* Flatten underside of upper jaw cleanly so hinged mandible sits below */
    if (sy < -0.58f) {
        float under = (-0.58f - sy) / 0.42f;
        y = -0.44f - 0.06f * under;
        x *= (1.0f - 0.35f * under);
    }

    /* Trailing back-of-skull billowing poison smoke taper strictly along -Z (-aim) */
    if (sz < -0.18f) {
        float backT = Clamp((-0.18f - sz) / 0.82f, 0.0f, 1.0f);
        float backPow = backT * backT;
        float swayX = sinf(ageSec * 4.2f + backT * 3.8f + seed) * 0.10f * backPow;
        float swayY = cosf(ageSec * 3.5f + backT * 3.2f + seed * 1.4f) * 0.08f * backPow;
        z -= 0.72f * backPow;
        x = x * (1.0f - 0.48f * backPow) + swayX;
        y = y * (1.0f - 0.34f * backPow) + 0.10f * backPow + swayY;
    }

    return (Vector3){ x, y, z };
}

static Vector3 VenomSkull_ToWorld(Vector3 center, Vector3 rightAxis, Vector3 upAxis,
                                  Vector3 fwdAxis, float meshR, Vector3 local)
{
    Vector3 p = center;
    p = Vector3Add(p, Vector3Scale(rightAxis, local.x * meshR));
    p = Vector3Add(p, Vector3Scale(upAxis,    local.y * meshR));
    p = Vector3Add(p, Vector3Scale(fwdAxis,   local.z * meshR));
    return p;
}

static Vector3 VenomSkull_DirToWorld(Vector3 rightAxis, Vector3 upAxis, Vector3 fwdAxis, Vector3 localN)
{
    Vector3 n = Vector3Add(Vector3Scale(rightAxis, localN.x),
                           Vector3Add(Vector3Scale(upAxis, localN.y), Vector3Scale(fwdAxis, localN.z)));
    return Vector3LengthSqr(n) > 1e-6f ? Vector3Normalize(n) : fwdAxis;
}

static void VenomSkull_DrawInternal(Vector3 origin, Vector3 dir, float t01, float ageSec,
                                    const VFX_VenomSkullConfig *cfgPtr, Camera3D cam)
{
    (void)cam;
    VFX_VenomSkullConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomSkull_DefaultConfig();
    t01 = Clamp(t01, 0.0f, 1.0f);
    float radius = cfg.radius > 0.25f ? cfg.radius : 0.25f;

    Vector3 flatFwd = { dir.x, 0.0f, dir.z };
    flatFwd = (Vector3LengthSqr(flatFwd) > 1e-6f) ? Vector3Normalize(flatFwd) : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 worldUp = (Vector3){ 0.0f, 1.0f, 0.0f };
    Vector3 sideWorld = Vector3Normalize(Vector3CrossProduct(flatFwd, worldUp));

    /* Compute world center & scale curve strictly along aim/rise */
    Vector3 center = origin;
    float scaleMul = 1.0f;
    float pitchDeg = 16.0f;
    if (cfg.mode == VFX_VENOM_SKULL_LUNGE) {
        float surge = 1.0f - expf(-t01 * 4.6f);
        float arcY = 0.12f * sinf(t01 * PI);
        center = Vector3Add(origin, Vector3Scale(flatFwd, cfg.travelDist * surge));
        center.y += arcY;
        scaleMul = 0.56f + 0.52f * VenomSkull_Smoothstep(0.0f, 0.20f, t01);
        pitchDeg = 16.0f;
    } else {
        float rise = 1.0f - powf(1.0f - t01, 2.2f);
        float sway = sinf(t01 * 2.0f * PI + cfg.seed) * 0.07f * radius;
        center.y += cfg.travelDist * rise;
        center = Vector3Add(center, Vector3Scale(sideWorld, sway));
        scaleMul = 0.62f + 0.48f * VenomSkull_Smoothstep(0.0f, 0.22f, t01);
        pitchDeg = 24.0f;
    }

    float gY = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    float minCenterY = (gY > -1000.0f ? gY : 0.0f) + radius * 0.62f;
    if (center.y < minCenterY) center.y = minCenterY;

    /* Strict world-space directional basis locked to cast->aim (NO camera billboarding) */
    float pitchRad = pitchDeg * DEG2RAD;
    Vector3 fwdAxis = Vector3Normalize(Vector3Add(Vector3Scale(flatFwd, cosf(pitchRad)),
                                                  Vector3Scale(worldUp, sinf(pitchRad))));
    Vector3 rightAxis = sideWorld;
    Vector3 upAxis = Vector3Normalize(Vector3CrossProduct(rightAxis, fwdAxis));

    float meshR = radius * scaleMul;
    float erode01 = VenomSkull_Smoothstep(0.58f, 1.0f, t01);
    float roarAngle = (14.0f + 22.0f * VenomSkull_Smoothstep(0.08f, 0.52f, t01)) * DEG2RAD;

    /* Precompute Part 0: 3D Cranium + Maxilla vertices & smooth normals */
    Vector3 crPos[VENOM_SKULL_V_SEGS + 1][VENOM_SKULL_U_SEGS + 1];
    Vector3 crNrm[VENOM_SKULL_V_SEGS + 1][VENOM_SKULL_U_SEGS + 1];
    for (int iv = 0; iv <= VENOM_SKULL_V_SEGS; iv++) {
        float v = (float)iv / (float)VENOM_SKULL_V_SEGS;
        float phi = (v - 0.5f) * PI; /* -PI/2 .. +PI/2 */
        float cPhi = cosf(phi), sPhi = sinf(phi);
        for (int iu = 0; iu <= VENOM_SKULL_U_SEGS; iu++) {
            float u = (float)iu / (float)VENOM_SKULL_U_SEGS;
            float theta = u * (2.0f * PI);
            float sx = cPhi * sinf(theta);
            float sy = sPhi;
            float sz = cPhi * cosf(theta);
            crPos[iv][iu] = VenomSkull_EvalCraniumLocal(sx, sy, sz, ageSec, cfg.seed);
        }
    }
    for (int iv = 0; iv <= VENOM_SKULL_V_SEGS; iv++) {
        int ivM = iv > 0 ? iv - 1 : 0;
        int ivP = iv < VENOM_SKULL_V_SEGS ? iv + 1 : VENOM_SKULL_V_SEGS;
        for (int iu = 0; iu <= VENOM_SKULL_U_SEGS; iu++) {
            int iuM = (iu == 0) ? (VENOM_SKULL_U_SEGS - 1) : (iu - 1);
            int iuP = (iu == VENOM_SKULL_U_SEGS) ? 1 : (iu + 1);
            Vector3 dU = Vector3Subtract(crPos[iv][iuP], crPos[iv][iuM]);
            Vector3 dV = Vector3Subtract(crPos[ivP][iu], crPos[ivM][iu]);
            Vector3 n = Vector3CrossProduct(dV, dU);
            if (Vector3LengthSqr(n) < 1e-7f) {
                n = Vector3Normalize(crPos[iv][iu]);
            } else {
                n = Vector3Normalize(n);
            }
            crNrm[iv][iu] = n;
        }
    }

    /* Precompute Part 1: Hinged 3D Lower Mandible arch rotating open by roarAngle */
    Vector3 jawPos[VENOM_SKULL_JAW_V + 1][VENOM_SKULL_JAW_U + 1];
    Vector3 jawNrm[VENOM_SKULL_JAW_V + 1][VENOM_SKULL_JAW_U + 1];
    Vector3 hinge = { 0.0f, -0.32f, 0.05f };
    float cR = cosf(roarAngle), sR = sinf(roarAngle);
    for (int iu = 0; iu <= VENOM_SKULL_JAW_U; iu++) {
        float u = (float)iu / (float)VENOM_SKULL_JAW_U; /* 0 = left hinge .. 0.5 = chin .. 1 = right hinge */
        float ang = (u - 0.5f) * PI;                    /* -PI/2 .. +PI/2 */
        float jawX = sinf(ang) * 0.36f;
        float jawZ = 0.04f + cosf(ang) * 0.64f;
        float jawY = -0.44f - 0.09f * cosf(ang);
        float tubeR = 0.068f + 0.032f * cosf(ang);
        Vector3 outDir = Vector3Normalize((Vector3){ sinf(ang), 0.0f, cosf(ang) });
        for (int iv = 0; iv <= VENOM_SKULL_JAW_V; iv++) {
            float v = (float)iv / (float)VENOM_SKULL_JAW_V;
            float a = v * (2.0f * PI);
            Vector3 offset = Vector3Add(Vector3Scale(outDir, cosf(a) * tubeR),
                                        (Vector3){ 0.0f, sinf(a) * tubeR * 1.15f, 0.0f });
            Vector3 p = { jawX + offset.x, jawY + offset.y, jawZ + offset.z };
            /* Rotate around X axis (rightAxis) at hinge: opens jaw downward (-Y) as +Z rotates down */
            Vector3 rel = Vector3Subtract(p, hinge);
            Vector3 rotP = {
                rel.x + hinge.x,
                rel.y * cR - rel.z * sR + hinge.y,
                rel.y * sR + rel.z * cR + hinge.z
            };
            Vector3 nLocal = Vector3Normalize(offset);
            Vector3 rotN = {
                nLocal.x,
                nLocal.y * cR - nLocal.z * sR,
                nLocal.y * sR + nLocal.z * cR
            };
            jawPos[iv][iu] = rotP;
            jawNrm[iv][iu] = rotN;
        }
    }

    /* Unified Five-Venom Độc Mặc & Bích Cổ palette */
    Vector3 shadowCol = { 0.018f, 0.062f, 0.040f };
    Vector3 bodyCol   = { 0.115f, 0.480f, 0.195f };
    Vector3 glowCol   = { 0.500f, 1.000f, 0.380f };

    bool hasShader = VenomSkull_EnsureShader();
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
            SkillManager_BeginShader(s_venomSkullShader.shader);
            float sh[3]  = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3]  = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3]  = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, cfg.smokeSpeed, erode01 };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, (float)pass };
            if (s_venomSkullShader.shadowColorLoc >= 0) SetShaderValue(s_venomSkullShader.shader, s_venomSkullShader.shadowColorLoc, sh,  SHADER_UNIFORM_VEC3);
            if (s_venomSkullShader.bodyColorLoc >= 0)   SetShaderValue(s_venomSkullShader.shader, s_venomSkullShader.bodyColorLoc,   bd,  SHADER_UNIFORM_VEC3);
            if (s_venomSkullShader.glowColorLoc >= 0)   SetShaderValue(s_venomSkullShader.shader, s_venomSkullShader.glowColorLoc,   gl,  SHADER_UNIFORM_VEC3);
            if (s_venomSkullShader.motionLoc >= 0)      SetShaderValue(s_venomSkullShader.shader, s_venomSkullShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_venomSkullShader.paramsLoc >= 0)      SetShaderValue(s_venomSkullShader.shader, s_venomSkullShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);

        /* Emit Part 0: 3D Cranium & Maxilla (UV bucket 0: u in [0..1]) */
        for (int iv = 0; iv < VENOM_SKULL_V_SEGS; iv++) {
            float v0 = (float)iv / (float)VENOM_SKULL_V_SEGS;
            float v1 = (float)(iv + 1) / (float)VENOM_SKULL_V_SEGS;
            for (int iu = 0; iu < VENOM_SKULL_U_SEGS; iu++) {
                float u0 = (float)iu / (float)VENOM_SKULL_U_SEGS;
                float u1 = (float)(iu + 1) / (float)VENOM_SKULL_U_SEGS;

                Vector3 w00 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, crPos[iv][iu]);
                Vector3 w01 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, crPos[iv][iu + 1]);
                Vector3 w10 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, crPos[iv + 1][iu]);
                Vector3 w11 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, crPos[iv + 1][iu + 1]);

                Vector3 n00 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, crNrm[iv][iu]);
                Vector3 n01 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, crNrm[iv][iu + 1]);
                Vector3 n10 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, crNrm[iv + 1][iu]);
                Vector3 n11 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, crNrm[iv + 1][iu + 1]);

                rlNormal3f(n00.x, n00.y, n00.z); rlTexCoord2f(u0, v0); rlVertex3f(w00.x, w00.y, w00.z);
                rlNormal3f(n10.x, n10.y, n10.z); rlTexCoord2f(u0, v1); rlVertex3f(w10.x, w10.y, w10.z);
                rlNormal3f(n11.x, n11.y, n11.z); rlTexCoord2f(u1, v1); rlVertex3f(w11.x, w11.y, w11.z);

                rlNormal3f(n00.x, n00.y, n00.z); rlTexCoord2f(u0, v0); rlVertex3f(w00.x, w00.y, w00.z);
                rlNormal3f(n11.x, n11.y, n11.z); rlTexCoord2f(u1, v1); rlVertex3f(w11.x, w11.y, w11.z);
                rlNormal3f(n01.x, n01.y, n01.z); rlTexCoord2f(u1, v0); rlVertex3f(w01.x, w01.y, w01.z);
            }
        }

        /* Emit Part 1: Hinged 3D Lower Mandible (UV bucket 1: u in [2..3]) */
        for (int iv = 0; iv < VENOM_SKULL_JAW_V; iv++) {
            float v0 = (float)iv / (float)VENOM_SKULL_JAW_V;
            float v1 = (float)(iv + 1) / (float)VENOM_SKULL_JAW_V;
            for (int iu = 0; iu < VENOM_SKULL_JAW_U; iu++) {
                float u0 = 2.0f + (float)iu / (float)VENOM_SKULL_JAW_U;
                float u1 = 2.0f + (float)(iu + 1) / (float)VENOM_SKULL_JAW_U;

                Vector3 w00 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, jawPos[iv][iu]);
                Vector3 w01 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, jawPos[iv][iu + 1]);
                Vector3 w10 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, jawPos[iv + 1][iu]);
                Vector3 w11 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR, jawPos[iv + 1][iu + 1]);

                Vector3 n00 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, jawNrm[iv][iu]);
                Vector3 n01 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, jawNrm[iv][iu + 1]);
                Vector3 n10 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, jawNrm[iv + 1][iu]);
                Vector3 n11 = VenomSkull_DirToWorld(rightAxis, upAxis, fwdAxis, jawNrm[iv + 1][iu + 1]);

                rlNormal3f(n00.x, n00.y, n00.z); rlTexCoord2f(u0, v0); rlVertex3f(w00.x, w00.y, w00.z);
                rlNormal3f(n10.x, n10.y, n10.z); rlTexCoord2f(u0, v1); rlVertex3f(w10.x, w10.y, w10.z);
                rlNormal3f(n11.x, n11.y, n11.z); rlTexCoord2f(u1, v1); rlVertex3f(w11.x, w11.y, w11.z);

                rlNormal3f(n00.x, n00.y, n00.z); rlTexCoord2f(u0, v0); rlVertex3f(w00.x, w00.y, w00.z);
                rlNormal3f(n11.x, n11.y, n11.z); rlTexCoord2f(u1, v1); rlVertex3f(w11.x, w11.y, w11.z);
                rlNormal3f(n01.x, n01.y, n01.z); rlTexCoord2f(u1, v0); rlVertex3f(w01.x, w01.y, w01.z);
            }
        }

        /* Emit Part 2: Dual 3D Orbital Soul-Flame Ribbons streaming backward along -fwdAxis
         * (2 crossed strips per eye, UV bucket 2: u in [4..5]) */
        for (int side = -1; side <= 1; side += 2) {
            float sx = (float)side;
            for (int plane = 0; plane < 2; plane++) {
                Vector3 ribSpan = (plane == 0)
                    ? (Vector3){ 0.0f, 1.0f, 0.0f }
                    : (Vector3){ sx * 0.75f, 0.0f, 0.65f };
                ribSpan = Vector3Normalize(ribSpan);

                for (int k = 0; k < VENOM_SKULL_FLAME_SEG; k++) {
                    float f0 = (float)k / (float)VENOM_SKULL_FLAME_SEG;
                    float f1 = (float)(k + 1) / (float)VENOM_SKULL_FLAME_SEG;

                    Vector3 c0 = {
                        sx * (0.24f + 0.34f * f0) + sinf(ageSec * 6.5f + f0 * 5.0f + sx) * 0.05f * f0,
                        0.08f + 0.22f * f0 + cosf(ageSec * 5.2f + f0 * 4.5f) * 0.05f * f0,
                        0.58f - 1.55f * f0
                    };
                    Vector3 c1 = {
                        sx * (0.24f + 0.34f * f1) + sinf(ageSec * 6.5f + f1 * 5.0f + sx) * 0.05f * f1,
                        0.08f + 0.22f * f1 + cosf(ageSec * 5.2f + f1 * 4.5f) * 0.05f * f1,
                        0.58f - 1.55f * f1
                    };
                    float hw0 = 0.145f * (1.0f - 0.55f * f0);
                    float hw1 = 0.145f * (1.0f - 0.55f * f1);

                    Vector3 a0 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR,
                                                    Vector3Subtract(c0, Vector3Scale(ribSpan, hw0)));
                    Vector3 b0 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR,
                                                    Vector3Add(c0, Vector3Scale(ribSpan, hw0)));
                    Vector3 a1 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR,
                                                    Vector3Subtract(c1, Vector3Scale(ribSpan, hw1)));
                    Vector3 b1 = VenomSkull_ToWorld(center, rightAxis, upAxis, fwdAxis, meshR,
                                                    Vector3Add(c1, Vector3Scale(ribSpan, hw1)));

                    rlNormal3f(fwdAxis.x, fwdAxis.y, fwdAxis.z);
                    rlTexCoord2f(4.0f + f0, 0.0f); rlVertex3f(a0.x, a0.y, a0.z);
                    rlTexCoord2f(4.0f + f1, 0.0f); rlVertex3f(a1.x, a1.y, a1.z);
                    rlTexCoord2f(4.0f + f1, 1.0f); rlVertex3f(b1.x, b1.y, b1.z);

                    rlTexCoord2f(4.0f + f0, 0.0f); rlVertex3f(a0.x, a0.y, a0.z);
                    rlTexCoord2f(4.0f + f1, 1.0f); rlVertex3f(b1.x, b1.y, b1.z);
                    rlTexCoord2f(4.0f + f0, 1.0f); rlVertex3f(b0.x, b0.y, b0.z);
                }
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

void VFX_ComposeVenomSkullEx(Vector3 origin, Vector3 dir, float t01,
                             const VFX_VenomSkullConfig *cfgPtr)
{
    VFX_VenomSkullConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomSkull_DefaultConfig();
    VenomSkull_DrawInternal(origin, dir, t01, t01 * 1.25f, &cfg, camera);
}

void VFX_ComposeVenomSkull(Vector3 origin, Vector3 dir, float radius, float t01)
{
    VFX_VenomSkullConfig cfg = VFX_VenomSkull_DefaultConfig();
    cfg.radius = radius;
    VFX_ComposeVenomSkullEx(origin, dir, t01, &cfg);
}

int VFX_VenomSkull_SpawnEx(Vector3 origin, Vector3 dir,
                           const VFX_VenomSkullConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < VENOM_SKULL_MAX_INST; i++) {
        if (!s_venomSkulls[i].active) { slot = i; break; }
        float t = s_venomSkulls[i].duration > 0.0f ? (s_venomSkulls[i].elapsed / s_venomSkulls[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    VFX_VenomSkullConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomSkull_DefaultConfig();
    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    s_venomSkulls[slot] = (VC_VenomSkullInst){
        .active = true,
        .origin = origin,
        .dir = fwd,
        .cfg = cfg,
        .elapsed = 0.0f,
        .duration = duration > 0.08f ? duration : 0.65f
    };
    return slot;
}

void VFX_VenomSkull_Kill(int handle)
{
    if (handle >= 0 && handle < VENOM_SKULL_MAX_INST) s_venomSkulls[handle].active = false;
}

static void VC_VenomSkull_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < VENOM_SKULL_MAX_INST; i++) {
        if (!s_venomSkulls[i].active) continue;
        s_venomSkulls[i].elapsed += dt;
        if (s_venomSkulls[i].elapsed >= s_venomSkulls[i].duration) {
            s_venomSkulls[i].active = false;
        }
    }
}

static void VC_VenomSkull_Draw3D(Camera3D cam)
{
    for (int i = 0; i < VENOM_SKULL_MAX_INST; i++) {
        if (!s_venomSkulls[i].active) continue;
        float t01 = s_venomSkulls[i].duration > 0.0f
            ? (s_venomSkulls[i].elapsed / s_venomSkulls[i].duration)
            : 1.0f;
        VenomSkull_DrawInternal(s_venomSkulls[i].origin, s_venomSkulls[i].dir,
                                t01, s_venomSkulls[i].elapsed, &s_venomSkulls[i].cfg, cam);
    }
}
