// vc_metal_slash.inl — Thin Preset Wrappers over Unified VFX_Slash + Metal Lance & Iaido Coil
// Slash arcs, crescent waves, and sever lines are now unified in common/vc_slash.inl.
#ifndef VC_METAL_SLASH_INL
#define VC_METAL_SLASH_INL

#ifndef PI
#define PI 3.1415926535f
#endif

#define VC_METAL_LANCE_MAX 16
#define VC_STEEL_GLINT_MAX 24
#define VC_IAIDO_COIL_MAX  8

typedef struct {
    bool    active;
    int     id;
    Vector3 pos;
    Vector3 dir;
    float   range;
    float   elapsed;
    float   duration;
} VC_IaidoCoilInst;

static VC_IaidoCoilInst s_iaidoCoils[VC_IAIDO_COIL_MAX];
static int              s_iaidoCoilNextId = 1;

typedef struct {
    bool    active;
    int     id;
    Vector3 pos;
    Vector3 dir;
    float   elapsed;
    float   duration;
    float   scale;
    float   seed;
} VC_SteelGlintInst;

static VC_SteelGlintInst s_steelGlints[VC_STEEL_GLINT_MAX];
static int               s_steelGlintNextId = 1;

typedef struct {
    bool    active;
    int     id;
    Vector3 pos;
    Vector3 dir;
    float   elapsed;
    float   duration;
    float   scale;
    float   rollDeg;
    Matrix  trailXf;
    int     trailHandle;
} VC_MetalLanceInst;

static VC_MetalLanceInst s_metalLances[VC_METAL_LANCE_MAX];
static int               s_metalLanceNextId = 1;

static inline Texture2D MetalSlash_GetMask(void)
{
    return VFX_Slash_GetMask();
}

static void MetalSlash_DrawDualRibbon(const RibbonPoint *bodyPts, const RibbonPoint *edgePts,
                                      const RibbonPoint *haloPts, int count, Camera3D cam,
                                      RibbonMode mode, Vector3 normal)
{
    VFXSlash_DrawDualRibbon(bodyPts, edgePts, haloPts, count, cam, mode, normal);
}

int VFX_MetalSlash_Spawn(Vector3 origin, Vector3 dir, Vector3 planeNormal,
                         float radius, float arcDeg, float duration,
                         float scale, bool groundScar)
{
    (void)groundScar; // Pure slash only
    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    cfg.shape       = VFX_SLASH_SHAPE_ARC;
    cfg.origin      = origin;
    cfg.dir         = dir;
    cfg.planeNormal = planeNormal;
    cfg.radius      = (radius > 0.2f) ? radius : 2.35f;
    cfg.width       = cfg.radius * 0.48f;
    cfg.arcDeg      = arcDeg;
    cfg.duration    = (duration > 0.05f) ? duration : 0.42f;
    cfg.scale       = (scale > 0.1f) ? scale : 1.0f;
    cfg.airEdge     = 0.55f;
    return VFX_Slash_Spawn(&cfg);
}

int VFX_MetalCrescentWave_Spawn(Vector3 origin, Vector3 dir, float rollDeg,
                                float range, float coneDeg, float duration, float scale)
{
    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    cfg.shape    = VFX_SLASH_SHAPE_CRESCENT_WAVE;
    cfg.origin   = origin;
    cfg.dir      = dir;
    cfg.tiltDeg  = rollDeg;
    cfg.range    = (range > 0.5f) ? range : 5.5f;
    cfg.arcDeg   = fmaxf(coneDeg, 125.0f);
    cfg.duration = (duration > 0.05f) ? duration : 0.45f;
    cfg.scale    = (scale > 0.1f) ? scale : 1.0f;
    cfg.airEdge  = 0.60f;
    return VFX_Slash_Spawn(&cfg);
}

int VFX_MetalSeverLine_Spawn(Vector3 startPos, Vector3 endPos, float duration, float scale)
{
    VFX_SlashConfig cfg = VFX_Slash_DefaultConfig(VFX_SLASH_PRESET_AIR_MACH);
    cfg.shape    = VFX_SLASH_SHAPE_SEVER_LINE;
    cfg.origin   = startPos;
    cfg.endPos   = endPos;
    cfg.duration = (duration > 0.05f) ? duration : 0.34f;
    cfg.scale    = (scale > 0.1f) ? scale : 1.0f;
    cfg.airEdge  = 0.40f;
    return VFX_Slash_Spawn(&cfg);
}

int VFX_SteelGlint_Spawn(Vector3 pos, Vector3 dir, float scale, float duration)
{
    int slot = -1;
    for (int i = 0; i < VC_STEEL_GLINT_MAX; i++) {
        if (!s_steelGlints[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;

    VC_SteelGlintInst *g = &s_steelGlints[slot];
    g->active   = true;
    g->id       = s_steelGlintNextId++;
    g->pos      = pos;
    g->dir      = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 1.0f, 0.0f, 0.0f };
    g->elapsed  = 0.0f;
    g->duration = (duration > 0.05f) ? duration : 0.22f;
    g->scale    = (scale > 0.1f) ? scale : 1.0f;
    g->seed     = (float)(g->id * 37 % 100) * 0.0628f;
    return g->id;
}

int VFX_MetalIaidoCoil_Spawn(Vector3 pos, Vector3 dir, float range, float duration)
{
    int slot = -1;
    for (int i = 0; i < VC_IAIDO_COIL_MAX; i++) {
        if (!s_iaidoCoils[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;

    VC_IaidoCoilInst *ic = &s_iaidoCoils[slot];
    ic->active   = true;
    ic->id       = s_iaidoCoilNextId++;
    ic->pos      = pos;
    ic->dir      = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    ic->range    = (range > 0.5f) ? range : 3.6f;
    ic->elapsed  = 0.0f;
    ic->duration = (duration > 0.05f) ? duration : 0.26f;
    return ic->id;
}

int VFX_MetalLance_Spawn(Vector3 pos, Vector3 dir, float scale, float duration)
{
    MetalBlade_InitMesh();
    int slot = -1;
    for (int i = 0; i < VC_METAL_LANCE_MAX; i++) {
        if (!s_metalLances[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        if (s_metalLances[0].trailHandle >= 0) VFX_KillTrail(s_metalLances[0].trailHandle);
    }

    Vector3 d = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    VC_MetalLanceInst *inst = &s_metalLances[slot];
    inst->active      = true;
    inst->id          = s_metalLanceNextId++;
    inst->pos         = pos;
    inst->dir         = d;
    inst->elapsed     = 0.0f;
    inst->duration    = (duration > 0.05f) ? duration : 0.65f;
    inst->scale       = (scale > 0.1f) ? scale : 1.0f;
    inst->rollDeg     = 0.0f;
    inst->trailXf     = MetalBlade_BuildTransform(pos, d, 0.0f, 1.0f);
    inst->trailHandle = VFX_ComposeTrail(&inst->trailXf, VC_MAT_METAL, 0.065f * inst->scale, 0.20f, TRAIL_PRESET_BLADE);
    return inst->id;
}

void VFX_MetalLance_SetPos(int handle, Vector3 pos, Vector3 dir)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_METAL_LANCE_MAX; i++) {
        if (s_metalLances[i].active && s_metalLances[i].id == handle) {
            s_metalLances[i].pos = pos;
            if (Vector3LengthSqr(dir) > 1e-5f) s_metalLances[i].dir = Vector3Normalize(dir);
            s_metalLances[i].trailXf = MetalBlade_BuildTransform(pos, s_metalLances[i].dir, s_metalLances[i].rollDeg, 1.0f);
            return;
        }
    }
}

void VFX_MetalLance_Kill(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_METAL_LANCE_MAX; i++) {
        if (s_metalLances[i].active && s_metalLances[i].id == handle) {
            if (s_metalLances[i].trailHandle >= 0) {
                VFX_TrailSetWidth(s_metalLances[i].trailHandle, 0.0f);
                VFX_Trail_Stop(s_metalLances[i].trailHandle);
                s_metalLances[i].trailHandle = -1;
            }
            VFX_CrystalShatter_Spawn(s_metalLances[i].pos, s_metalLances[i].dir, 3.2f, 5, 0.08f, VFX_CRYSTAL_STYLE_STEEL);
            s_metalLances[i].active = false;
            return;
        }
    }
}

void VC_MetalSlash_Update(float dt)
{
    for (int i = 0; i < VC_METAL_LANCE_MAX; i++) {
        VC_MetalLanceInst *inst = &s_metalLances[i];
        if (!inst->active) continue;
        inst->elapsed += dt;
        inst->rollDeg += 1080.0f * dt;
        inst->trailXf = MetalBlade_BuildTransform(inst->pos, inst->dir, inst->rollDeg, 1.0f);
        if (inst->elapsed >= inst->duration) {
            if (inst->trailHandle >= 0) {
                VFX_TrailSetWidth(inst->trailHandle, 0.0f);
                VFX_KillTrail(inst->trailHandle);
                inst->trailHandle = -1;
            }
            inst->active = false;
        }
    }
    for (int i = 0; i < VC_STEEL_GLINT_MAX; i++) {
        if (!s_steelGlints[i].active) continue;
        s_steelGlints[i].elapsed += dt;
        if (s_steelGlints[i].elapsed >= s_steelGlints[i].duration) {
            s_steelGlints[i].active = false;
        }
    }
    for (int i = 0; i < VC_IAIDO_COIL_MAX; i++) {
        if (!s_iaidoCoils[i].active) continue;
        s_iaidoCoils[i].elapsed += dt;
        if (s_iaidoCoils[i].elapsed >= s_iaidoCoils[i].duration) {
            s_iaidoCoils[i].active = false;
        }
    }
}

void VFX_MetalIaidoCoil_Draw(Vector3 pos, Vector3 dir, float progress, float range, Camera3D cam)
{
    if (progress < 0.0f || progress >= 1.0f) return;
    Vector3 d = { dir.x, 0.0f, dir.z };
    d = (Vector3LengthSqr(d) > 1e-5f) ? Vector3Normalize(d) : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 rgt = { -d.z, 0.0f, d.x };

    float reach = range * (0.25f + 0.75f * Clamp(progress / 0.75f, 0.0f, 1.0f));
    static RibbonPoint bodyPts[12];
    static RibbonPoint edgePts[12];
    Color steelDark = (Color){ 28, 36, 48, 255 };
    Color silverHot = (Color){ 220, 240, 255, 255 };
    float alpha = 0.40f + 0.55f * progress;

    for (int i = 0; i < 12; i++) {
        float u = (float)i / 11.0f;
        Vector3 wp = Vector3Add(pos, Vector3Scale(d, reach * u));
        wp.y = VFX_GroundHeightFromMap(wp.x, wp.z, NULL) + 0.06f;
        float env = (1.0f - u * 0.65f) * ((u < 0.1f) ? (u / 0.1f) : 1.0f);

        bodyPts[i].position  = wp;
        bodyPts[i].halfWidth = 0.075f * env;
        bodyPts[i].tint      = ColorAlpha(steelDark, Clamp(alpha * 0.80f, 0.0f, 1.0f));
        bodyPts[i].v         = u;

        edgePts[i].position  = wp;
        edgePts[i].halfWidth = 0.022f * env;
        edgePts[i].tint      = VC_Premultiply(silverHot, Clamp(alpha * 0.90f, 0.0f, 1.0f));
        edgePts[i].v         = u;
    }
    MetalSlash_DrawDualRibbon(bodyPts, edgePts, NULL, 12, cam, RIBBON_WORLD_UP, (Vector3){ 0.0f, 1.0f, 0.0f });

    Vector3 hiltPos = Vector3Add(pos, Vector3Add(Vector3Scale(rgt, -0.18f), (Vector3){ 0.0f, 0.78f, 0.0f }));
    float starRad   = 0.14f + 0.12f * progress;
    float streakLen = 0.45f + 1.15f * powf(progress, 2.0f);
    VFX_DrawOpticalStarburstStreak(hiltPos, (Color){ 255, 248, 224, 255 }, (Color){ 214, 228, 245, 255 },
                                   starRad, streakLen, 0.022f, 0.70f + 0.60f * progress, cam);
}

void VC_MetalSlash_Draw3D(Camera3D cam)
{
    (void)cam;
    bool anyLance = false;
    for (int i = 0; i < VC_METAL_LANCE_MAX; i++) {
        if (s_metalLances[i].active) { anyLance = true; break; }
    }
    if (anyLance && s_bladeShader.id != 0 && s_subSteel.mesh.vertexCount > 0) {
        s_bladeDrawMat.shader = s_bladeShader;
        float now = TimeFX_Elapsed();
        if (s_bladeLocTime >= 0) SetShaderValue(s_bladeShader, s_bladeLocTime, &now, SHADER_UNIFORM_FLOAT);

        float bladeBase[4] = { 0.52f, 0.58f, 0.68f, 1.0f };
        float bladeRim[4]  = { 0.82f, 0.92f, 1.00f, 1.0f };
        float goldBase[4]  = { 0.85f, 0.65f, 0.22f, 1.0f };
        float goldRim[4]   = { 1.00f, 0.88f, 0.45f, 1.0f };

        for (int i = 0; i < VC_METAL_LANCE_MAX; i++) {
            const VC_MetalLanceInst *inst = &s_metalLances[i];
            if (!inst->active) continue;
            Matrix xf = MetalBlade_BuildTransform(inst->pos, inst->dir, inst->rollDeg, 0.92f * inst->scale);
            float ph = (float)i * 0.7f;
            if (s_bladeLocPhase >= 0) SetShaderValue(s_bladeShader, s_bladeLocPhase, &ph, SHADER_UNIFORM_FLOAT);

            float mode = 0.0f;
            if (s_bladeLocPartMode >= 0)  SetShaderValue(s_bladeShader, s_bladeLocPartMode,  &mode,      SHADER_UNIFORM_FLOAT);
            if (s_bladeLocBaseColor >= 0) SetShaderValue(s_bladeShader, s_bladeLocBaseColor, bladeBase, SHADER_UNIFORM_VEC4);
            if (s_bladeLocRimColor >= 0)  SetShaderValue(s_bladeShader, s_bladeLocRimColor,  bladeRim,  SHADER_UNIFORM_VEC4);
            DrawMesh(s_subSteel.mesh, s_bladeDrawMat, xf);

            mode = 1.0f;
            if (s_bladeLocPartMode >= 0)  SetShaderValue(s_bladeShader, s_bladeLocPartMode,  &mode,     SHADER_UNIFORM_FLOAT);
            if (s_bladeLocBaseColor >= 0) SetShaderValue(s_bladeShader, s_bladeLocBaseColor, goldBase, SHADER_UNIFORM_VEC4);
            if (s_bladeLocRimColor >= 0)  SetShaderValue(s_bladeShader, s_bladeLocRimColor,  goldRim,  SHADER_UNIFORM_VEC4);
            DrawMesh(s_subGold.mesh, s_bladeDrawMat, xf);
        }
    }

    // Pooled Iaido aiming seams + hilt starburst glints
    for (int i = 0; i < VC_IAIDO_COIL_MAX; i++) {
        const VC_IaidoCoilInst *ic = &s_iaidoCoils[i];
        if (!ic->active || ic->duration <= 1e-4f) continue;
        float t01 = Clamp(ic->elapsed / ic->duration, 0.0f, 0.999f);
        VFX_MetalIaidoCoil_Draw(ic->pos, ic->dir, t01, ic->range, cam);
    }

    // Refined Wuxia Steel Glint (Kiếm Mang): crisp bounded 3D crossed-diamond blade
    // flash + ultra-thin tangent spark hairlines (zero screen-spanning laser lines or fuzzy orbs).
    for (int i = 0; i < VC_STEEL_GLINT_MAX; i++) {
        const VC_SteelGlintInst *g = &s_steelGlints[i];
        if (!g->active || g->duration <= 1e-4f) continue;

        float t01 = Clamp(g->elapsed / g->duration, 0.0f, 1.0f);
        float flash = (t01 < 0.16f) ? (t01 / 0.16f) : powf(Clamp(1.0f - (t01 - 0.16f) / 0.84f, 0.0f, 1.0f), 1.60f);
        if (flash <= 0.01f) continue;

        float sc = g->scale;
        Vector3 fwd = g->dir;
        Vector3 upRef = (fabsf(fwd.y) < 0.90f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
        Vector3 rgt = Vector3Normalize(Vector3CrossProduct(upRef, fwd));
        Vector3 up  = Vector3CrossProduct(fwd, rgt);
        Vector3 toCam = Vector3Normalize(Vector3Subtract(cam.position, g->pos));
        Vector3 camRgt = Vector3CrossProduct((Vector3){ 0.0f, 1.0f, 0.0f }, toCam);
        if (Vector3LengthSqr(camRgt) < 1e-5f) camRgt = rgt;
        else camRgt = Vector3Normalize(camRgt);
        Vector3 camUp = Vector3CrossProduct(toCam, camRgt);

        // Dual-pass: Pass 0 = crisp dark gunmetal contrast backing; Pass 1 = blazing platinum-gold diamond flash
        for (int pass = 0; pass < 2; pass++) {
            VFXRenderScope scope = VFXRender_BeginDraw(
                (pass == 0) ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
                (pass == 0) ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
                false);
            rlSetTexture(0);
            rlDisableBackfaceCulling();
            rlBegin(RL_TRIANGLES);

            // 1. Bounded 4-point calligraphic diamond blade glint (main axis tilted 12 deg + crisp perpendicular star)
            float mainLen = (0.38f + 0.42f * sinf(t01 * PI)) * sc;
            float crossLen = mainLen * 0.42f;
            float mainW = ((pass == 0) ? 0.036f : 0.018f) * sc * flash;
            float crossW = ((pass == 0) ? 0.026f : 0.013f) * sc * flash;
            Vector3 axA = Vector3Normalize(Vector3Add(Vector3Scale(camRgt, 0.96f), Vector3Scale(camUp, 0.28f)));
            Vector3 axB = Vector3Normalize(Vector3Add(Vector3Scale(camRgt, -0.28f), Vector3Scale(camUp, 0.96f)));

            Color cCenter, cTip;
            if (pass == 0) {
                unsigned char aB = (unsigned char)Clamp(flash * 210.0f, 0.0f, 255.0f);
                cCenter = (Color){ 14, 18, 28, aB };
                cTip    = (Color){ 14, 18, 28, 0 };
            } else {
                cCenter = VC_Premultiply((Color){ 255, 248, 220, 255 }, Clamp(flash * 1.25f, 0.0f, 1.0f));
                cTip    = (Color){ 0, 0, 0, 0 };
            }

            // Two crossed razor-tapered 4-triangle diamonds
            for (int arm = 0; arm < 2; arm++) {
                Vector3 uAx = (arm == 0) ? axA : axB;
                Vector3 vAx = (arm == 0) ? axB : axA;
                float len   = (arm == 0) ? mainLen : crossLen;
                float wid   = (arm == 0) ? mainW   : crossW;

                Vector3 pPos = Vector3Add(g->pos, Vector3Scale(uAx,  len));
                Vector3 pNeg = Vector3Add(g->pos, Vector3Scale(uAx, -len));
                Vector3 wPos = Vector3Add(g->pos, Vector3Scale(vAx,  wid));
                Vector3 wNeg = Vector3Add(g->pos, Vector3Scale(vAx, -wid));

                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(g->pos.x, g->pos.y, g->pos.z);
                rlColor4ub(cTip.r,    cTip.g,    cTip.b,    cTip.a);    rlVertex3f(pPos.x,   pPos.y,   pPos.z);
                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(wPos.x,   wPos.y,   wPos.z);

                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(g->pos.x, g->pos.y, g->pos.z);
                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(wNeg.x,   wNeg.y,   wNeg.z);
                rlColor4ub(cTip.r,    cTip.g,    cTip.b,    cTip.a);    rlVertex3f(pPos.x,   pPos.y,   pPos.z);

                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(g->pos.x, g->pos.y, g->pos.z);
                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(wPos.x,   wPos.y,   wPos.z);
                rlColor4ub(cTip.r,    cTip.g,    cTip.b,    cTip.a);    rlVertex3f(pNeg.x,   pNeg.y,   pNeg.z);

                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(g->pos.x, g->pos.y, g->pos.z);
                rlColor4ub(cTip.r,    cTip.g,    cTip.b,    cTip.a);    rlVertex3f(pNeg.x,   pNeg.y,   pNeg.z);
                rlColor4ub(cCenter.r, cCenter.g, cCenter.b, cCenter.a); rlVertex3f(wNeg.x,   wNeg.y,   wNeg.z);
            }

            // 2. Crisp needle spark hairlines shooting along the cut tangent
            static const float kAng[5]   = { 0.0f, 0.34f, -0.34f, 0.68f, -0.68f };
            static const float kPitch[5] = { 0.18f, -0.14f, 0.24f, 0.08f, -0.22f };
            static const float kSpd[5]   = { 1.15f, 0.92f, 0.88f, 0.72f, 0.76f };

            for (int k = 0; k < 5; k++) {
                float a = kAng[k] + sinf(g->seed + (float)k * 1.7f) * 0.12f;
                float p = kPitch[k] + cosf(g->seed + (float)k * 2.3f) * 0.08f;
                Vector3 sd = Vector3Normalize(
                    Vector3Add(Vector3Add(Vector3Scale(fwd, cosf(a)), Vector3Scale(rgt, sinf(a))),
                               Vector3Scale(up, p)));
                Vector3 perp = Vector3CrossProduct(sd, toCam);
                if (Vector3LengthSqr(perp) < 1e-5f) perp = up;
                else perp = Vector3Normalize(perp);

                float travel = (0.12f + 1.05f * kSpd[k] * powf(t01, 0.55f)) * sc;
                float segLen = (0.34f * kSpd[k] * (1.0f - 0.55f * t01)) * sc;
                float halfW  = ((pass == 0) ? 0.014f : 0.007f) * sc * flash;

                Vector3 head = Vector3Add(g->pos, Vector3Scale(sd, travel));
                Vector3 tail = Vector3Add(g->pos, Vector3Scale(sd, fmaxf(0.0f, travel - segLen)));
                Vector3 mid  = Vector3Lerp(tail, head, 0.65f);
                Vector3 lPt  = Vector3Subtract(mid, Vector3Scale(perp, halfW));
                Vector3 rPt  = Vector3Add(mid,      Vector3Scale(perp, halfW));

                Color cHead, cTail;
                if (pass == 0) {
                    unsigned char aBody = (unsigned char)Clamp(flash * 195.0f, 0.0f, 255.0f);
                    cHead = (Color){ 16, 20, 30, aBody };
                    cTail = (Color){ 16, 20, 30, 0 };
                } else {
                    cHead = VC_Premultiply((k == 0) ? (Color){ 255, 246, 210, 255 } : (Color){ 216, 232, 248, 255 },
                                           Clamp(flash * 1.15f, 0.0f, 1.0f));
                    cTail = (Color){ 0, 0, 0, 0 };
                }

                rlColor4ub(cTail.r, cTail.g, cTail.b, cTail.a); rlVertex3f(tail.x, tail.y, tail.z);
                rlColor4ub(cHead.r, cHead.g, cHead.b, cHead.a); rlVertex3f(lPt.x,  lPt.y,  lPt.z);
                rlColor4ub(cHead.r, cHead.g, cHead.b, cHead.a); rlVertex3f(rPt.x,  rPt.y,  rPt.z);

                rlColor4ub(cHead.r, cHead.g, cHead.b, cHead.a); rlVertex3f(lPt.x,  lPt.y,  lPt.z);
                rlColor4ub(cHead.r, cHead.g, cHead.b, cHead.a); rlVertex3f(head.x, head.y, head.z);
                rlColor4ub(cHead.r, cHead.g, cHead.b, cHead.a); rlVertex3f(rPt.x,  rPt.y,  rPt.z);
            }

            rlEnd();
            rlEnableBackfaceCulling();
            VFXRender_EndDraw(&scope);
        }
    }
}

#endif /* VC_METAL_SLASH_INL */
