// vc_metal_slash.inl — Thin Preset Wrappers over Unified VFX_Slash + Metal Lance & Iaido Coil
// Slash arcs, crescent waves, and sever lines are now unified in common/vc_slash.inl.
#ifndef VC_METAL_SLASH_INL
#define VC_METAL_SLASH_INL

#ifndef PI
#define PI 3.1415926535f
#endif

#define VC_METAL_LANCE_MAX 16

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
    cfg.duration = (duration > 0.05f) ? duration : 0.38f;
    cfg.scale    = (scale > 0.1f) ? scale : 1.0f;
    cfg.airEdge  = 0.75f;
    return VFX_Slash_Spawn(&cfg);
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
    VFX_DrawOpticalStarburstStreak(hiltPos, (Color){ 255, 255, 255, 255 }, (Color){ 205, 232, 255, 255 },
                                   starRad, streakLen, 0.024f, 0.65f + 0.55f * progress, cam);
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
}

#endif /* VC_METAL_SLASH_INL */
