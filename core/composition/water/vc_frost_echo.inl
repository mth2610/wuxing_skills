// ============================================================================
// vc_frost_echo.inl — Primary VFX: Frozen Humanoid Ice-Statue Clone (Tuyết Ảnh)
// ============================================================================
// Renders a frozen glacial-ice statue of the character's actual humanoid Model
// locked in the exact skeletal pose captured at spawn time (snapshots up to 64
// GPU-skinning 3x4 affine bone matrices into inst->boneRows[192], with clean
// fallback to static bind pose if unskinned).
//
// Dedicated 3D world/local-space glacial ice shader (`core/shaders/frost_echo.{vs,fs}`):
//   - Zero UV-atlas seams (no crystal-spike primitives, no per-face UV hacks)
//   - 2-pass refractive volume (inner back shell -> outer refractive front shell)
//   - Beer-Lambert glacial sapphire interior absorption (strong bright-bg darken%)
//   - Bottom-to-top flash-freeze crystallization front + 3D spreading stress cracks
//   - True posed humanoid shadow pass + full-body 3-height crystal shatter on end
//
// Zero malloc/free; static pools only. Never unloads caller's Model.
// Included once by core/composition/water/water.inl.
// ============================================================================

#ifndef VC_FROST_ECHO_INL
#define VC_FROST_ECHO_INL

#include <math.h>
#include <string.h>

#define VC_FROST_ECHO_MAX       12
#define VC_FROST_ECHO_MAX_BONES 64

typedef struct {
    bool                active;
    int                 id;
    VFX_FrostEchoConfig cfg;
    float               elapsed;
    bool                detonated;
    int                 inkHandle;
    int                 qiHandle;
    bool                hasSkinning;
    int                 boneCount;
    Vector4             boneRows[VC_FROST_ECHO_MAX_BONES * 3];
} VC_FrostEchoInst;

static VC_FrostEchoInst    s_frostEchoes[VC_FROST_ECHO_MAX];
static int                 s_frostEchoNextId   = 1;
static VFX_FrostEchoConfig s_frostEchoLiveCfg;
static bool                s_frostEchoLiveInit = false;

static Shader s_feShader               = {0};
static bool   s_feShaderInit           = false;
static int    s_feLocWorldFromShader   = -1;
static int    s_feLocSkinned           = -1;
static int    s_feLocBoneRows          = -1;
static int    s_feLocOriginY           = -1;
static int    s_feLocHeight            = -1;
static int    s_feLocRimeExpand        = -1;
static int    s_feLocViewPos           = -1;
static int    s_feLocBaseColor         = -1;
static int    s_feLocRimColor          = -1;
static int    s_feLocFreezeY           = -1;
static int    s_feLocCrack             = -1;
static int    s_feLocOpacity           = -1;
static int    s_feLocIsBackFace        = -1;
static int    s_feLocHasScene          = -1;
static int    s_feLocSceneTex          = -1;
static int    s_feLocStyle             = -1;

/* Static-buffer glowing spectral Jian blade mesh (zero malloc/free) */
#define FE_SWORD_MAX_TRIS 28
static float s_feSwordVerts[FE_SWORD_MAX_TRIS * 9];
static float s_feSwordNorms[FE_SWORD_MAX_TRIS * 9];
static float s_feSwordUVs[FE_SWORD_MAX_TRIS * 6];
static int   s_feSwordTris = 0;
static Mesh  s_feSwordMesh = {0};
static bool  s_feSwordInit = false;

static void FrostEcho_SwordTri(Vector3 a, Vector3 b, Vector3 c)
{
    if (s_feSwordTris >= FE_SWORD_MAX_TRIS) return;
    Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
    n = Vector3LengthSqr(n) > 1e-10f ? Vector3Normalize(n) : (Vector3){ 0.0f, 1.0f, 0.0f };
    int base = s_feSwordTris * 3;
    Vector3 p[3] = { a, b, c };
    for (int k = 0; k < 3; ++k) {
        int vi = base + k;
        s_feSwordVerts[vi * 3 + 0] = p[k].x;
        s_feSwordVerts[vi * 3 + 1] = p[k].y;
        s_feSwordVerts[vi * 3 + 2] = p[k].z;
        s_feSwordNorms[vi * 3 + 0] = n.x;
        s_feSwordNorms[vi * 3 + 1] = n.y;
        s_feSwordNorms[vi * 3 + 2] = n.z;
        s_feSwordUVs[vi * 2 + 0]   = 0.5f;
        s_feSwordUVs[vi * 2 + 1]   = 0.5f;
    }
    s_feSwordTris++;
}

/* Unit Jian along +Z: z=-0.22 pommel, z=0.00 crossguard, z=1.00 needle tip. */
static void FrostEcho_EnsureSwordMesh(void)
{
    if (s_feSwordInit) return;
    s_feSwordInit = true;
    s_feSwordTris = 0;

    Vector3 tip   = { 0.0f,  0.0f,   1.00f };
    Vector3 mR    = { 0.055f, 0.0f,  0.76f };
    Vector3 mT    = { 0.0f,  0.020f, 0.76f };
    Vector3 mL    = {-0.055f, 0.0f,  0.76f };
    Vector3 mB    = { 0.0f, -0.020f, 0.76f };
    Vector3 bR    = { 0.068f, 0.0f,  0.00f };
    Vector3 bT    = { 0.0f,  0.026f, 0.00f };
    Vector3 bL    = {-0.068f, 0.0f,  0.00f };
    Vector3 bB    = { 0.0f, -0.026f, 0.00f };
    Vector3 pom   = { 0.0f,  0.0f,  -0.22f };

    /* Needle tip 4-face pyramid */
    FrostEcho_SwordTri(tip, mT, mR); FrostEcho_SwordTri(tip, mL, mT);
    FrostEcho_SwordTri(tip, mB, mL); FrostEcho_SwordTri(tip, mR, mB);
    /* Blade fuller 4 quads */
    FrostEcho_SwordTri(mR, mT, bT); FrostEcho_SwordTri(mR, bT, bR);
    FrostEcho_SwordTri(mT, mL, bL); FrostEcho_SwordTri(mT, bL, bT);
    FrostEcho_SwordTri(mL, mB, bB); FrostEcho_SwordTri(mL, bB, bL);
    FrostEcho_SwordTri(mB, mR, bR); FrostEcho_SwordTri(mB, bR, bB);
    /* Grip & pommel taper */
    FrostEcho_SwordTri(bR, bT, pom); FrostEcho_SwordTri(bT, bL, pom);
    FrostEcho_SwordTri(bL, bB, pom); FrostEcho_SwordTri(bB, bR, pom);
    /* Swept crossguard wings */
    Vector3 gL = {-0.20f, 0.0f, 0.02f}, gR = {0.20f, 0.0f, 0.02f};
    Vector3 gF = { 0.0f,  0.0f, 0.07f}, gK = {0.0f,  0.0f,-0.04f};
    Vector3 gU = { 0.0f,  0.032f, 0.01f}, gD = {0.0f, -0.032f, 0.01f};
    FrostEcho_SwordTri(gL, gU, gF); FrostEcho_SwordTri(gL, gK, gU);
    FrostEcho_SwordTri(gR, gF, gU); FrostEcho_SwordTri(gR, gU, gK);
    FrostEcho_SwordTri(gL, gF, gD); FrostEcho_SwordTri(gL, gD, gK);
    FrostEcho_SwordTri(gR, gD, gF); FrostEcho_SwordTri(gR, gK, gD);

    s_feSwordMesh.vertexCount   = s_feSwordTris * 3;
    s_feSwordMesh.triangleCount = s_feSwordTris;
    s_feSwordMesh.vertices      = s_feSwordVerts;
    s_feSwordMesh.normals       = s_feSwordNorms;
    s_feSwordMesh.texcoords     = s_feSwordUVs;
    UploadMesh(&s_feSwordMesh, false);
}

static void FrostEcho_InitResources(void)
{
    if (s_feShaderInit) return;

    s_feShader = ResourceManager_LoadShader("core/shaders/frost_echo.vs",
                                            "core/shaders/frost_echo.fs");
    if (s_feShader.id != 0) {
        s_feShader.locs[SHADER_LOC_MATRIX_MODEL]  = GetShaderLocation(s_feShader, "matModel");
        s_feShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s_feShader, "matNormal");

        s_feLocWorldFromShader = GetShaderLocation(s_feShader, "u_worldFromShaderSpace");
        s_feLocSkinned         = GetShaderLocation(s_feShader, "u_skinned");
        /* ENGINE_LANDMINES §25: query "[0]" first (desktop GL), fall back to base name (rlvk) */
        s_feLocBoneRows = GetShaderLocation(s_feShader, "u_boneRows[0]");
        if (s_feLocBoneRows < 0) {
            s_feLocBoneRows = GetShaderLocation(s_feShader, "u_boneRows");
        }
        s_feLocOriginY    = GetShaderLocation(s_feShader, "u_originY");
        s_feLocHeight     = GetShaderLocation(s_feShader, "u_height");
        s_feLocRimeExpand = GetShaderLocation(s_feShader, "u_rimeExpand");
        s_feLocViewPos    = GetShaderLocation(s_feShader, "u_viewPos");
        s_feLocBaseColor  = GetShaderLocation(s_feShader, "u_baseColor");
        s_feLocRimColor   = GetShaderLocation(s_feShader, "u_rimColor");
        s_feLocFreezeY    = GetShaderLocation(s_feShader, "u_freezeY");
        s_feLocCrack      = GetShaderLocation(s_feShader, "u_crack");
        s_feLocOpacity    = GetShaderLocation(s_feShader, "u_opacity");
        s_feLocIsBackFace = GetShaderLocation(s_feShader, "u_isBackFace");
        s_feLocHasScene   = GetShaderLocation(s_feShader, "u_hasScene");
        s_feLocSceneTex   = GetShaderLocation(s_feShader, "u_sceneTex");
        s_feLocStyle      = GetShaderLocation(s_feShader, "u_style");
    }
    s_feShaderInit = true;
}

VFX_FrostEchoConfig VFX_FrostEcho_DefaultConfig(void)
{
    VFX_FrostEchoConfig cfg = {0};
    cfg.scale        = 1.0f;
    cfg.height       = 1.78f;
    cfg.radius       = 0.42f;
    cfg.holdSecs     = 0.58f;
    cfg.shatterChips = 18;
    cfg.bodyColor    = (Color){ 12, 62, 138, 245 };
    cfg.rimColor     = (Color){ 208, 248, 255, 255 };
    cfg.shatterOnEnd = true;
    return cfg;
}

VFX_FrostEchoConfig *VFX_FrostEcho_GetLiveConfig(void)
{
    if (!s_frostEchoLiveInit) {
        s_frostEchoLiveCfg = VFX_FrostEcho_DefaultConfig();
        s_frostEchoLiveCfg.holdSecs = 0.95f;
        s_frostEchoLiveInit = true;
    }
    return &s_frostEchoLiveCfg;
}

static const char *const k_feStyleNames[2] = { "ICE STATUE", "SPECTRAL SWORD" };

int VFX_FrostEcho_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_FrostEchoConfig *c = (VFX_FrostEchoConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Style", "Frost Echo", VFX_PARAM_ENUM, &c->style, 0, 1, 0, 0, 1.0f, k_feStyleNames, 2 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Scale", "Frost Echo", VFX_PARAM_FLOAT, &c->scale, 0, 0, 0.6f, 1.8f, 0.05f, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Radius m", "Frost Echo", VFX_PARAM_FLOAT, &c->radius, 0, 0, 0.2f, 1.0f, 0.02f, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Hold s", "Frost Echo", VFX_PARAM_FLOAT, &c->holdSecs, 0, 0, 0.2f, 2.0f, 0.05f, NULL, 0 };
    if (n < maxParams) outParams[n++] = (VFX_ParamDef){ "Shatter Chips", "Frost Echo", VFX_PARAM_INT, &c->shatterChips, 6, 32, 0, 0, 0, NULL, 0 };
    return n;
}

static VC_FrostEchoInst *FrostEcho_Find(int handle)
{
    if (handle <= 0) return NULL;
    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        if (s_frostEchoes[i].active && s_frostEchoes[i].id == handle) return &s_frostEchoes[i];
    }
    return NULL;
}

static void FrostEcho_StopAux(VC_FrostEchoInst *inst)
{
    if (!inst) return;
    if (inst->inkHandle > 0) { VFX_InkSpread_Kill(inst->inkHandle); inst->inkHandle = 0; }
    if (inst->qiHandle > 0)  { VFX_QiStrands_Kill(inst->qiHandle);  inst->qiHandle  = 0; }
}

static void FrostEcho_SnapshotPose(VC_FrostEchoInst *inst, const Model *model)
{
    inst->hasSkinning = false;
    inst->boneCount   = 0;
    if (!model || !model->boneMatrices || model->skeleton.boneCount <= 0) return;

    int count = model->skeleton.boneCount;
    if (count > VC_FROST_ECHO_MAX_BONES) count = VC_FROST_ECHO_MAX_BONES;

    /* Guard against uninitialized/zero bone matrices (e.g. headless fixture before CharacterModel_Draw) */
    bool anyValid = false;
    for (int b = 0; b < count; b++) {
        Matrix bm = model->boneMatrices[b];
        float diag = fabsf(bm.m0) + fabsf(bm.m5) + fabsf(bm.m10);
        if (isfinite(diag) && diag > 0.1f) {
            anyValid = true;
            break;
        }
    }
    if (!anyValid) return;

    for (int b = 0; b < count; b++) {
        Matrix bm = model->boneMatrices[b];
        float diag = fabsf(bm.m0) + fabsf(bm.m5) + fabsf(bm.m10);
        if (!isfinite(diag) || diag < 1e-4f) {
            bm = MatrixIdentity();
        }
        inst->boneRows[b * 3 + 0] = (Vector4){ bm.m0, bm.m4, bm.m8,  bm.m12 };
        inst->boneRows[b * 3 + 1] = (Vector4){ bm.m1, bm.m5, bm.m9,  bm.m13 };
        inst->boneRows[b * 3 + 2] = (Vector4){ bm.m2, bm.m6, bm.m10, bm.m14 };
    }
    inst->boneCount   = count;
    inst->hasSkinning = true;
}

int VFX_FrostEcho_Spawn(Vector3 pos, Vector3 forward, const VFX_FrostEchoConfig *cfgIn)
{
    FrostEcho_InitResources();

    int slot = -1;
    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        if (!s_frostEchoes[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        FrostEcho_StopAux(&s_frostEchoes[0]);
    }

    VFX_FrostEchoConfig cfg = cfgIn ? *cfgIn : VFX_FrostEcho_DefaultConfig();
    if (cfg.scale <= 0.05f) cfg.scale = 1.0f;
    if (cfg.height < 0.6f)  cfg.height = 1.78f;
    if (cfg.radius < 0.15f) cfg.radius = 0.42f;
    if (cfg.holdSecs < 0.15f) cfg.holdSecs = 0.58f;
    if (cfg.shatterChips < 6) cfg.shatterChips = 18;
    if (cfg.bodyColor.a == 0) cfg.bodyColor = (Color){ 12, 62, 138, 245 };
    if (cfg.rimColor.a == 0)  cfg.rimColor  = (Color){ 208, 248, 255, 255 };

    Vector3 fwd = { forward.x, 0.0f, forward.z };
    float fl = Vector3Length(fwd);
    fwd = (fl > 0.01f) ? Vector3Scale(fwd, 1.0f / fl) : (Vector3){ 0.0f, 0.0f, 1.0f };
    if (!cfg.hasYaw) {
        cfg.yawRad = atan2f(fwd.x, fwd.z);
    }

    VC_FrostEchoInst *inst = &s_frostEchoes[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active      = true;
    inst->id          = s_frostEchoNextId++;
    if (s_frostEchoNextId <= 0) s_frostEchoNextId = 1;
    inst->cfg         = cfg;
    inst->cfg.pos     = pos;
    inst->cfg.forward = fwd;

    FrostEcho_SnapshotPose(inst, &inst->cfg.model);

    if (!cfg.skipGroundInk) {
        /* Subtle frozen footprint at boots + gentle cold-vapor spiral that frames the silhouette */
        VFX_InkSpreadConfig ic = VFX_InkSpread_DefaultConfig();
        ic.variant  = VFX_INK_GLACIAL_FROST;
        ic.radius   = cfg.radius * 2.75f;
        ic.inward   = false;
        ic.density  = 0.78f;
        ic.emission = 1.15f;
        inst->inkHandle = VFX_InkSpread_SpawnEx(pos, &ic, cfg.holdSecs + 0.22f);

        VFX_QiStrandsConfig qc = VFX_QiStrands_DefaultConfig();
        qc.variant     = VFX_QI_STRANDS_GLACIAL_WIND;
        qc.radius      = cfg.radius * 2.15f;
        qc.strandCount = 3;
        qc.ribbonWidth = 0.16f;
        qc.swirlSpeed  = 1.15f;
        inst->qiHandle = VFX_QiStrands_SpawnEx(pos, &qc, cfg.holdSecs + 0.10f);
    }

    return inst->id;
}

static void FrostEcho_DoDetonate(VC_FrostEchoInst *inst)
{
    if (!inst || inst->detonated) return;
    inst->detonated = true;
    FrostEcho_StopAux(inst);

    float h = inst->cfg.height * inst->cfg.scale;
    int chipsEach = inst->cfg.shatterChips / 3;
    if (chipsEach < 4) chipsEach = 4;

    /* Full-body 3-height statue shatter: hips, chest, and head */
    Vector3 pHips  = { inst->cfg.pos.x, inst->cfg.pos.y + h * 0.36f, inst->cfg.pos.z };
    Vector3 pChest = { inst->cfg.pos.x, inst->cfg.pos.y + h * 0.64f, inst->cfg.pos.z };
    Vector3 pHead  = { inst->cfg.pos.x, inst->cfg.pos.y + h * 0.88f, inst->cfg.pos.z };

    VFX_CrystalShatter_Spawn(pHips,  (Vector3){ 0.0f, 1.0f, 0.0f }, 4.2f, chipsEach,     0.12f, VFX_CRYSTAL_STYLE_ICE);
    VFX_CrystalShatter_Spawn(pChest, (Vector3){ 0.0f, 1.0f, 0.0f }, 4.8f, chipsEach + 2, 0.13f, VFX_CRYSTAL_STYLE_ICE);
    VFX_CrystalShatter_Spawn(pHead,  (Vector3){ 0.0f, 1.0f, 0.0f }, 3.9f, chipsEach,     0.10f, VFX_CRYSTAL_STYLE_ICE);

    VFX_ComposeNeedleBurst(
        (Vector3){ inst->cfg.pos.x, inst->cfg.pos.y + 0.08f, inst->cfg.pos.z },
        (Vector3){ 0.0f, 1.0f, 0.0f },
        inst->cfg.radius * 3.6f, 0.26f, VFX_NEEDLE_FROST_CRYSTAL);
    VFX_SpawnShockRing(pChest, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_ICE, inst->cfg.radius * 3.2f, 0.26f);

    /* Authentic snow & frost-shard burst — FREE AIRBORNE (no DEM bed): the
     * frozen clone shatters into airborne snow/shards, not a grain carpet
     * that settles on the ground under the statue. */
    VFX_GranularSandConfig gcfg = VFX_GranularSand_DefaultConfig();
    VFX_GranularSand_ApplyPreset(&gcfg, VFX_GRANULAR_PRESET_FROST_SNOW_FREE_DRIFT);
    gcfg.grainCount     = 460;
    gcfg.spreadRadius   = inst->cfg.radius * 1.65f;
    gcfg.bedRadius      = 0.0f;
    gcfg.chargeDuration = 0.0f;
    gcfg.launchSpeed    = 6.8f;
    gcfg.swirlSpeed     = 5.5f;
    gcfg.lifetime       = 1.35f;
    VFX_ComposeGranularSandEx(pHips, Vector3Add(pChest, Vector3Scale(inst->cfg.forward, 1.8f)), &gcfg);

    inst->active = false;
}

void VFX_FrostEcho_Detonate(int handle)
{
    VC_FrostEchoInst *inst = FrostEcho_Find(handle);
    if (inst) FrostEcho_DoDetonate(inst);
}

void VFX_FrostEcho_Kill(int handle)
{
    VC_FrostEchoInst *inst = FrostEcho_Find(handle);
    if (!inst) return;
    FrostEcho_StopAux(inst);
    inst->active = false;
}

void VC_FrostEcho_Update(float dt)
{
    bool anyActive = false;
    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        VC_FrostEchoInst *inst = &s_frostEchoes[i];
        if (!inst->active) continue;
        inst->elapsed += dt;
        if (inst->elapsed >= inst->cfg.holdSecs) {
            if (inst->cfg.shatterOnEnd) {
                FrostEcho_DoDetonate(inst);
            } else {
                if (inst->cfg.style == VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD) {
                    Vector3 chest = { inst->cfg.pos.x, inst->cfg.pos.y + inst->cfg.height * inst->cfg.scale * 0.55f, inst->cfg.pos.z };
                    VFX_ComposeNeedleBurst(chest, (Vector3){ 0.0f, 1.0f, 0.0f }, inst->cfg.radius * 1.85f, 0.22f, VFX_NEEDLE_FROST_CRYSTAL);
                }
                FrostEcho_StopAux(inst);
                inst->active = false;
            }
        } else {
            anyActive = true;
        }
    }
    if (anyActive) {
        SceneTargets_RequestSceneSnapshot();
    }
}

static Matrix FrostEcho_BuildModelTransform(const VC_FrostEchoInst *inst)
{
    float t01    = Clamp(inst->elapsed / fmaxf(inst->cfg.holdSecs, 0.05f), 0.0f, 1.0f);
    float s      = inst->cfg.scale;
    float tremor = (t01 > 0.72f)
        ? sinf(inst->elapsed * 82.0f) * 0.011f * ((t01 - 0.72f) / 0.28f)
        : 0.0f;

    Matrix matScale = MatrixScale(s, s, s);
    Matrix matRot   = MatrixRotateY(inst->cfg.yawRad);
    Matrix matTrans = MatrixTranslate(inst->cfg.pos.x + tremor, inst->cfg.pos.y, inst->cfg.pos.z);
    Matrix worldXf  = MatrixMultiply(MatrixMultiply(matScale, matRot), matTrans);
    return MatrixMultiply(inst->cfg.model.transform, worldXf);
}

void VC_FrostEcho_DrawShadowPass(void)
{
    Shader depthShader = EnvShadow_GetDepthShader();
    Shader skinShader  = EnvShadow_HasSkinnedDepthShader() ? EnvShadow_GetSkinnedDepthShader() : depthShader;
    if (depthShader.id == 0) return;

    Material staticMat = ProceduralMesh_GetPassthroughMaterial(depthShader);
    Material skinMat   = ProceduralMesh_GetPassthroughMaterial(skinShader);

    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        const VC_FrostEchoInst *inst = &s_frostEchoes[i];
        if (!inst->active || inst->cfg.model.meshCount <= 0 || !inst->cfg.model.meshes) continue;
        if (inst->cfg.style == VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD) continue;

        Matrix finalXf = FrostEcho_BuildModelTransform(inst);
        bool useSkin = inst->hasSkinning && inst->boneCount > 0 && EnvShadow_HasSkinnedDepthShader();
        if (useSkin) {
            EnvShadow_SetSkinnedBoneRows(inst->boneRows, inst->boneCount);
        }
        Material passMat = useSkin ? skinMat : staticMat;
        for (int m = 0; m < inst->cfg.model.meshCount; m++) {
            if (inst->cfg.model.meshes[m].vertexCount <= 0) continue;
            DrawMesh(inst->cfg.model.meshes[m], passMat, finalXf);
        }
        if (useSkin) {
            rlEnableShader(depthShader.id);
        }
    }
}

void VC_FrostEcho_Draw3D(Camera3D cam)
{
    (void)cam;
    bool any = false;
    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        if (s_frostEchoes[i].active) { any = true; break; }
    }
    if (!any) return;

    Environment_BeginShadowBatch();
    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        if (!s_frostEchoes[i].active) continue;
        if (s_frostEchoes[i].cfg.style == VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD) continue;
        Environment_DrawSmartShadow(s_frostEchoes[i].cfg.pos, ENV_SHAPE_SPHERE,
                                    s_frostEchoes[i].cfg.radius * 1.15f,
                                    s_frostEchoes[i].cfg.radius * 1.35f);
    }
    Environment_EndShadowBatch();
}

void VC_FrostEcho_DrawRefraction(Camera3D cam)
{
    bool any = false;
    for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
        if (s_frostEchoes[i].active && s_frostEchoes[i].cfg.model.meshCount > 0) {
            any = true;
            break;
        }
    }
    if (!any) return;

    FrostEcho_InitResources();
    if (s_feShader.id == 0) return;

    Texture2D sceneTex            = SceneTargets_GetSceneSnapshotTexture();
    Matrix    worldFromShader     = MatrixInvert(GetCameraMatrix(cam));
    Material  passMat             = ProceduralMesh_GetPassthroughMaterial(s_feShader);

    for (int pass = 0; pass < 2; pass++) {
        bool isBack = (pass == 0);
        VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, !isBack);
        rlSetCullFace(isBack ? RL_CULL_FACE_FRONT : RL_CULL_FACE_BACK);
        rlDrawRenderBatchActive();
        SkillManager_BeginShader(s_feShader);

        if (s_feLocWorldFromShader >= 0) {
            SetShaderValueMatrix(s_feShader, s_feLocWorldFromShader, worldFromShader);
        }
        if (s_feLocViewPos >= 0) {
            SetShaderValue(s_feShader, s_feLocViewPos, &cam.position, SHADER_UNIFORM_VEC3);
        }

        int   hasScene   = (!isBack && sceneTex.id != 0) ? 1 : 0;
        float backF      = isBack ? 1.0f : 0.0f;
        float rimeExpand = 0.0f;
        if (s_feLocHasScene >= 0)   SetShaderValue(s_feShader, s_feLocHasScene, &hasScene, SHADER_UNIFORM_INT);
        if (s_feLocIsBackFace >= 0) SetShaderValue(s_feShader, s_feLocIsBackFace, &backF, SHADER_UNIFORM_FLOAT);
        if (s_feLocRimeExpand >= 0) SetShaderValue(s_feShader, s_feLocRimeExpand, &rimeExpand, SHADER_UNIFORM_FLOAT);
        if (hasScene && s_feLocSceneTex >= 0) {
            SetShaderValueTexture(s_feShader, s_feLocSceneTex, sceneTex);
        }

        for (int i = 0; i < VC_FROST_ECHO_MAX; i++) {
            const VC_FrostEchoInst *inst = &s_frostEchoes[i];
            if (!inst->active || inst->cfg.model.meshCount <= 0 || !inst->cfg.model.meshes) continue;

            int   style   = (inst->cfg.style == VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD) ? 1 : 0;
            float t01     = Clamp(inst->elapsed / fmaxf(inst->cfg.holdSecs, 0.05f), 0.0f, 1.0f);
            float freezeY = style == 1
                          ? (Clamp(inst->elapsed / 0.09f, 0.0f, 1.0f) * 1.25f)
                          : (Clamp(inst->elapsed / 0.14f, 0.0f, 1.0f) * 1.25f);
            float crack   = style == 1
                          ? Clamp((t01 - 0.62f) / 0.38f, 0.0f, 1.0f)
                          : (0.18f + 0.96f * t01 * t01);
            float opacity = style == 1
                          ? (Clamp(inst->elapsed / 0.05f, 0.35f, 1.0f) * (1.0f - Clamp((t01 - 0.80f) / 0.20f, 0.0f, 1.0f)))
                          : Clamp(inst->elapsed / 0.04f, 0.25f, 1.0f);
            float skinned = inst->hasSkinning ? 1.0f : 0.0f;
            float originY = inst->cfg.pos.y;
            float height  = inst->cfg.height * inst->cfg.scale;
            Vector4 baseC = ColorNormalize(inst->cfg.bodyColor);
            Vector4 rimC  = ColorNormalize(inst->cfg.rimColor);

            if (s_feLocStyle >= 0)     SetShaderValue(s_feShader, s_feLocStyle, &style, SHADER_UNIFORM_INT);
            if (s_feLocSkinned >= 0)   SetShaderValue(s_feShader, s_feLocSkinned, &skinned, SHADER_UNIFORM_FLOAT);
            if (s_feLocOriginY >= 0)   SetShaderValue(s_feShader, s_feLocOriginY, &originY, SHADER_UNIFORM_FLOAT);
            if (s_feLocHeight >= 0)    SetShaderValue(s_feShader, s_feLocHeight, &height, SHADER_UNIFORM_FLOAT);
            if (s_feLocBaseColor >= 0) SetShaderValue(s_feShader, s_feLocBaseColor, &baseC, SHADER_UNIFORM_VEC4);
            if (s_feLocRimColor >= 0)  SetShaderValue(s_feShader, s_feLocRimColor, &rimC, SHADER_UNIFORM_VEC4);
            if (s_feLocFreezeY >= 0)   SetShaderValue(s_feShader, s_feLocFreezeY, &freezeY, SHADER_UNIFORM_FLOAT);
            if (s_feLocCrack >= 0)     SetShaderValue(s_feShader, s_feLocCrack, &crack, SHADER_UNIFORM_FLOAT);
            if (s_feLocOpacity >= 0)   SetShaderValue(s_feShader, s_feLocOpacity, &opacity, SHADER_UNIFORM_FLOAT);

            if (inst->hasSkinning && inst->boneCount > 0 && s_feLocBoneRows >= 0) {
                SetShaderValueV(s_feShader, s_feLocBoneRows, inst->boneRows,
                                SHADER_UNIFORM_VEC4, inst->boneCount * 3);
            }

            Matrix finalXf = FrostEcho_BuildModelTransform(inst);
            for (int m = 0; m < inst->cfg.model.meshCount; m++) {
                if (inst->cfg.model.meshes[m].vertexCount <= 0) continue;
                DrawMesh(inst->cfg.model.meshes[m], passMat, finalXf);
            }

            if (style == 1 && inst->cfg.showSpectralBlade && !isBack) {
                FrostEcho_EnsureSwordMesh();
                if (s_feSwordMesh.vaoId != 0) {
                    float zeroSkin = 0.0f;
                    float len = (inst->cfg.bladeLength > 0.25f) ? inst->cfg.bladeLength : 1.85f;
                    float yawS = inst->cfg.yawRad + inst->cfg.bladeYawOffRad;
                    float pitchS = -inst->cfg.bladePitchDeg * (PI / 180.0f);
                    Vector3 handW;
                    if (inst->cfg.hasBladeHandPos) {
                        handW = Vector3Transform(inst->cfg.bladeHandLocal, finalXf);
                    } else {
                        Vector3 handOff = {
                            cosf(inst->cfg.yawRad) * 0.22f + sinf(inst->cfg.yawRad) * 0.24f,
                            height * 0.60f,
                            -sinf(inst->cfg.yawRad) * 0.22f + cosf(inst->cfg.yawRad) * 0.24f
                        };
                        handW = Vector3Add(inst->cfg.pos, handOff);
                    }
                    Matrix mS = MatrixScale(1.0f, 1.0f, len);
                    Matrix mR = MatrixMultiply(MatrixRotateX(pitchS), MatrixRotateY(yawS));
                    Matrix mT = MatrixTranslate(handW.x, handW.y, handW.z);
                    Matrix swordXf = MatrixMultiply(MatrixMultiply(mS, mR), mT);
                    Vector4 bladeBase = { 0.35f, 0.85f, 1.0f, 1.0f };
                    Vector4 bladeRim  = { 0.96f, 0.99f, 1.0f, 1.0f };
                    if (s_feLocSkinned >= 0)   SetShaderValue(s_feShader, s_feLocSkinned, &zeroSkin, SHADER_UNIFORM_FLOAT);
                    if (s_feLocBaseColor >= 0) SetShaderValue(s_feShader, s_feLocBaseColor, &bladeBase, SHADER_UNIFORM_VEC4);
                    if (s_feLocRimColor >= 0)  SetShaderValue(s_feShader, s_feLocRimColor, &bladeRim, SHADER_UNIFORM_VEC4);
                    DrawMesh(s_feSwordMesh, passMat, swordXf);
                }
            }
        }

        rlDrawRenderBatchActive();
        SkillManager_EndShader();
        rlSetCullFace(RL_CULL_FACE_BACK);
        VFXRender_EndDraw(&scope);
    }
}

#endif /* VC_FROST_ECHO_INL */
