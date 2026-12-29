// ============================================================================
// vc_volumetric_qi_transfer.inl — Pure 3D Raymarched A->B Qi Transfer / Wave
// ============================================================================
// Pure generalized 3D volumetric A->B energy transfer VFX (endpoints decoupled
// into standalone VOLUMETRIC ARCANE NODE so conduits attach cleanly to any
// hand, weapon, character, boss, or formation node without forced rings):
//   - Full-resolution 3D volumetric raymarch (zero half-res blur):
//       * 5 styles: SINUOUS, DIRECT_BEAM, TWIN_HELIX, ARC_SIPHON, QI_WAVE
//       * 8 dual-endpoint A -> Mid -> B palettes (+ optional custom RGB override)
//       * Striated aurora silk veils + 3 braided incandescent Lorentzian ribbons
//         + 2 hair-thin rotating outer sheath threads + traveling surge pulses
//       * QI_WAVE: non-continuous aerodynamic Chưởng Khí palm blast A -> B
//       * Tight oriented bounding box (OBB) ray clipping + adaptive stride
//   - Crisp depth-occluded 3D helical embers, 4-pt diamond stars & surge flare
//   - Live runtime SetEndpoints, SetIntensity, ReplayFront & graceful Stop API
// Included once by core/composition/visual_composer.c after vc_volumetric_raymarch_shared.inl.
// ============================================================================

#ifndef VC_VOLUMETRIC_QI_TRANSFER_INL
#define VC_VOLUMETRIC_QI_TRANSFER_INL

#define VC_VQT_MAX_INSTANCES 16
#define VC_VQT_STOP_FADE_SEC 0.35f

static const char *const k_vqtStyleNames[VFX_QI_TRANSFER_STYLE_COUNT] = {
    "SINUOUS",
    "DIRECT BEAM",
    "TWIN HELIX",
    "ARC SIPHON",
    "QI WAVE"
};

static const char *const k_vqtPaletteNames[VFX_QI_TRANSFER_PALETTE_COUNT] = {
    "DEMONIC VOID",
    "JADE SOUL",
    "BLOOD MOON",
    "GOLDEN FLAME",
    "FROST STREAM",
    "EARTH LEYLINE",
    "TAIJI DUAL",
    "THUNDER ARC"
};

typedef struct {
    Vector3 colA;
    Vector3 colMid;
    Vector3 colB;
    Vector3 colCore;
    Vector3 colSmoke;
    Color   lightA;
    Color   lightB;
} VQT_PaletteColors;

static const VQT_PaletteColors k_vqtPalettes[VFX_QI_TRANSFER_PALETTE_COUNT] = {
    // 0: DEMONIC VOID (Tử Linh — Ma Khí signature: deep violet -> indigo -> electric cyan)
    {
        .colA     = { 0.56f, 0.08f, 1.00f },
        .colMid   = { 0.36f, 0.11f, 1.00f },
        .colB     = { 0.03f, 0.62f, 1.00f },
        .colCore  = { 0.96f, 0.91f, 1.00f },
        .colSmoke = { 0.022f, 0.010f, 0.044f },
        .lightA   = { 172, 74, 255, 255 },
        .lightB   = { 58, 190, 255, 255 }
    },
    // 1: JADE SOUL (Bích Hồn — emerald -> spirit turquoise -> azure)
    {
        .colA     = { 0.03f, 0.96f, 0.58f },
        .colMid   = { 0.04f, 0.80f, 0.76f },
        .colB     = { 0.08f, 0.48f, 1.00f },
        .colCore  = { 0.86f, 1.00f, 0.95f },
        .colSmoke = { 0.012f, 0.032f, 0.028f },
        .lightA   = { 52, 245, 162, 255 },
        .lightB   = { 72, 162, 255, 255 }
    },
    // 2: BLOOD MOON (Huyết Nguyệt — crimson scarlet -> rose magenta -> ember orange)
    {
        .colA     = { 1.00f, 0.05f, 0.18f },
        .colMid   = { 0.98f, 0.08f, 0.34f },
        .colB     = { 1.00f, 0.34f, 0.06f },
        .colCore  = { 1.00f, 0.90f, 0.84f },
        .colSmoke = { 0.042f, 0.010f, 0.016f },
        .lightA   = { 255, 58, 86, 255 },
        .lightB   = { 255, 118, 48, 255 }
    },
    // 3: GOLDEN FLAME (Kim Diễm — molten flame -> imperial gold -> pale sunlit gold)
    {
        .colA     = { 1.00f, 0.34f, 0.04f },
        .colMid   = { 1.00f, 0.66f, 0.10f },
        .colB     = { 1.00f, 0.86f, 0.34f },
        .colCore  = { 1.00f, 0.98f, 0.86f },
        .colSmoke = { 0.034f, 0.022f, 0.014f },
        .lightA   = { 255, 128, 38, 255 },
        .lightB   = { 255, 218, 102, 255 }
    },
    // 4: FROST STREAM (Hàn Băng — deep sapphire -> glacial teal -> pale frost cyan)
    {
        .colA     = { 0.06f, 0.30f, 0.95f },
        .colMid   = { 0.06f, 0.74f, 0.96f },
        .colB     = { 0.52f, 0.92f, 1.00f },
        .colCore  = { 0.90f, 0.98f, 1.00f },
        .colSmoke = { 0.016f, 0.028f, 0.048f },
        .lightA   = { 58, 128, 255, 255 },
        .lightB   = { 128, 232, 255, 255 }
    },
    // 5: EARTH LEYLINE (Hậu Thổ — basalt amber -> molten ochre -> jade-gold earth)
    {
        .colA     = { 0.76f, 0.32f, 0.06f },
        .colMid   = { 0.94f, 0.56f, 0.12f },
        .colB     = { 0.88f, 0.78f, 0.28f },
        .colCore  = { 1.00f, 0.93f, 0.72f },
        .colSmoke = { 0.036f, 0.026f, 0.018f },
        .lightA   = { 225, 120, 46, 255 },
        .lightB   = { 240, 206, 88, 255 }
    },
    // 6: TAIJI DUAL (Thái Cực — yin ink-indigo -> celestial silver -> yang gold)
    {
        .colA     = { 0.16f, 0.22f, 0.52f },
        .colMid   = { 0.54f, 0.68f, 0.92f },
        .colB     = { 1.00f, 0.86f, 0.46f },
        .colCore  = { 0.98f, 0.98f, 0.96f },
        .colSmoke = { 0.014f, 0.016f, 0.026f },
        .lightA   = { 92, 122, 220, 255 },
        .lightB   = { 255, 222, 128, 255 }
    },
    // 7: THUNDER ARC (Lôi Đình — electric violet -> plasma cobalt -> arc cyan)
    {
        .colA     = { 0.48f, 0.16f, 1.00f },
        .colMid   = { 0.16f, 0.56f, 1.00f },
        .colB     = { 0.42f, 0.94f, 1.00f },
        .colCore  = { 0.94f, 0.98f, 1.00f },
        .colSmoke = { 0.020f, 0.020f, 0.040f },
        .lightA   = { 142, 82, 255, 255 },
        .lightB   = { 112, 236, 255, 255 }
    }
};

typedef struct {
    bool                           active;
    int                            id;
    VFX_VolumetricQiTransferConfig config;
    float                          timer;
    float                          frontTimer;
    float                          intensity;
    bool                           stopping;
    float                          stopTimer;
} VC_VolumetricQiTransferInst;

typedef struct {
    bool   tried;
    Shader shader;
    int    locNoiseTex;
    int    locSceneTex;
    int    locDepthTex;
    int    locOriginLen;
    int    locPhaseParams;
    int    locStyleParams;
    int    locStreamParams;
    int    locFlowParams;
    int    locBoxMin;
    int    locBoxMax;
    int    locEnvParams;
    int    locSeedParams;
    int    locCamPos;
    int    locCamR;
    int    locCamU;
    int    locCamF;
    int    locDirR;
    int    locDirU;
    int    locDirF;
    int    locColA;
    int    locColMid;
    int    locColB;
    int    locColCore;
    int    locColSmoke;
} VC_VolumetricQiTransferShader;

static VC_VolumetricQiTransferInst    s_vqtInstances[VC_VQT_MAX_INSTANCES];
static VC_VolumetricQiTransferShader  s_vqtSh = { 0 };
static VFX_VolumetricQiTransferConfig s_liveVolQiTransferConfig;
static bool                           s_vqtLiveInit = false;
static int                            s_vqtNextId = 1;
static int                            s_vqtActiveCount = 0;
static bool                           s_vqtPreparedThisFrame = false;

const char *VFX_VolumetricQiTransferStyle_Name(VFX_VolumetricQiTransferStyle style)
{
    int idx = (int)style;
    if (idx < 0 || idx >= VFX_QI_TRANSFER_STYLE_COUNT) idx = 0;
    return k_vqtStyleNames[idx];
}

const char *VFX_VolumetricQiTransferPalette_Name(VFX_VolumetricQiTransferPalette palette)
{
    int idx = (int)palette;
    if (idx < 0 || idx >= VFX_QI_TRANSFER_PALETTE_COUNT) idx = 0;
    return k_vqtPaletteNames[idx];
}

VFX_VolumetricQiTransferPalette VFX_VolumetricQiTransferPalette_FromMaterial(VC_MaterialId mat)
{
    switch (mat)
    {
        case VC_MAT_WATER:
        case VC_MAT_ICE:
            return VFX_QI_TRANSFER_PALETTE_FROST_STREAM;
        case VC_MAT_WOOD:
        case VC_MAT_QI:
            return VFX_QI_TRANSFER_PALETTE_JADE_SOUL;
        case VC_MAT_FIRE:
        case VC_MAT_METAL:
        case VC_MAT_HOLY:
            return VFX_QI_TRANSFER_PALETTE_GOLDEN_FLAME;
        case VC_MAT_EARTH:
            return VFX_QI_TRANSFER_PALETTE_EARTH_LEYLINE;
        case VC_MAT_TAIJI:
            return VFX_QI_TRANSFER_PALETTE_TAIJI_DUAL;
        case VC_MAT_LIGHTNING:
            return VFX_QI_TRANSFER_PALETTE_THUNDER_ARC;
        case VC_MAT_POISON:
            return VFX_QI_TRANSFER_PALETTE_BLOOD_MOON;
        case VC_MAT_VOID:
        default:
            return VFX_QI_TRANSFER_PALETTE_DEMONIC_VOID;
    }
}

static VQT_PaletteColors VQT_ResolveColors(const VFX_VolumetricQiTransferConfig *cfg)
{
    if (cfg->useCustomColors) {
        return (VQT_PaletteColors){
            .colA     = cfg->colorA,
            .colMid   = cfg->colorMid,
            .colB     = cfg->colorB,
            .colCore  = cfg->colorCore,
            .colSmoke = cfg->colorSmoke,
            .lightA   = VR_ColorFromVec3(cfg->colorA),
            .lightB   = VR_ColorFromVec3(cfg->colorB)
        };
    }
    int idx = (int)cfg->palette;
    if (idx < 0 || idx >= VFX_QI_TRANSFER_PALETTE_COUNT) idx = 0;
    return k_vqtPalettes[idx];
}

static inline Vector3 VQT_EvalHue(const VQT_PaletteColors *pal, float u)
{
    Vector3 ab = VR_Vec3Lerp(pal->colA, pal->colMid, VR_Smoothstep(0.04f, 0.57f, u));
    return VR_Vec3Lerp(ab, pal->colB, VR_Smoothstep(0.48f, 0.95f, u));
}

typedef struct {
    Vector3 dirR;
    Vector3 dirU;
    Vector3 dirF;
    float   dist;
    float   bendAmpMeters;
    float   animT;
    float   front;
    float   head;
    float   lifeEnv;
    Vector3 boxMin;
    Vector3 boxMax;
} VQT_Metrics;

// Exact CPU mirror of volumetric_qi_transfer.fs's vqt_spineXY()
static Vector2 VQT_EvalSpineLocal(float u, const VFX_VolumetricQiTransferConfig *cfg, const VQT_Metrics *m)
{
    const float pi = 3.1415926535f;
    const float twoPi = 6.283185307f;
    float uc = Clamp(u, 0.0f, 1.0f);
    float edge = sinf(pi * uc);
    float ang = twoPi * uc;
    float t = m->animT;

    if (cfg->style == VFX_QI_TRANSFER_STYLE_DIRECT_BEAM) {
        float sx = m->bendAmpMeters * 0.14f * edge * (sinf(ang * 2.0f - t * 3.2f) + 0.45f * sinf(ang * 3.0f + t * 2.1f));
        float sy = m->bendAmpMeters * 0.11f * edge * (cosf(ang * 2.0f - t * 2.7f) + 0.40f * sinf(ang * 3.0f - t * 1.9f));
        return (Vector2){ sx, sy };
    }
    if (cfg->style == VFX_QI_TRANSFER_STYLE_TWIN_HELIX) {
        float sx = -m->bendAmpMeters * 0.30f * sinf(ang);
        float sy = m->bendAmpMeters * 0.24f * edge * (0.75f + 0.25f * cosf(ang - t * 0.9f));
        return (Vector2){ sx, sy };
    }
    if (cfg->style == VFX_QI_TRANSFER_STYLE_ARC_SIPHON) {
        float sx = -m->bendAmpMeters * 0.52f * edge * (sinf(ang - 0.2f) + 0.22f * sinf(ang * 2.0f - t * 1.4f));
        float sy = m->bendAmpMeters * 1.38f * edge * (1.0f + 0.10f * sinf(ang * 1.5f - t * 1.1f))
                 + edge * cfg->radius * 0.18f * sinf(ang * 3.0f - t * 1.8f);
        return (Vector2){ sx, sy };
    }
    if (cfg->style == VFX_QI_TRANSFER_STYLE_QI_WAVE) {
        float sx = -m->bendAmpMeters * 0.24f * edge * sinf(ang * 0.5f);
        float sy =  m->bendAmpMeters * 0.20f * edge * (1.0f + 0.12f * cosf(ang - t * 2.4f));
        return (Vector2){ sx, sy };
    }

    float w1 = 0.08f * sinf(t * 0.79f);
    float w2 = 0.08f * sinf(t * 0.57f);
    float shift = 0.16f * sinf(t * 0.92f);
    float pathX = sinf(ang) + (0.155f + w1) * edge + (0.08f + w2) * sinf(ang * 1.5f) + shift * sinf(ang * 2.0f);
    float rippleX = edge * cfg->radius * (0.28f * sinf(ang * 2.5f - 1.31f * t) + 0.15f * sinf(ang * 3.5f - 0.83f * t + 1.0f));
    float sx = -m->bendAmpMeters * pathX + rippleX;
    float sy = m->bendAmpMeters * 0.36f * edge * (0.62f + 0.28f * sinf(ang - t * 0.65f) + 0.16f * cosf(ang * 2.0f + 0.5f))
             + edge * cfg->radius * 0.18f * cosf(ang * 2.5f - 1.15f * t);
    return (Vector2){ sx, sy };
}

static inline Vector3 VQT_LocalToWorld(Vector3 origin, const VQT_Metrics *m, float lx, float ly, float lz)
{
    return (Vector3){
        origin.x + m->dirR.x * lx + m->dirU.x * ly + m->dirF.x * lz,
        origin.y + m->dirR.y * lx + m->dirU.y * ly + m->dirF.y * lz,
        origin.z + m->dirR.z * lx + m->dirU.z * ly + m->dirF.z * lz
    };
}

// Compute strictly right-handed orthonormal conduit frame (cross(dirR, dirU) == dirF)
// and tight local OBB for any A->B endpoints and style.
static void VQT_ComputeMetrics(const VC_VolumetricQiTransferInst *inst, VQT_Metrics *m)
{
    const VFX_VolumetricQiTransferConfig *cfg = &inst->config;
    Vector3 ab = Vector3Subtract(cfg->endPos, cfg->startPos);
    float dist = Vector3Length(ab);
    Vector3 dirF;
    if (dist < 0.25f) {
        dist = 0.25f;
        dirF = (Vector3){ 1.0f, 0.0f, 0.0f };
    } else {
        dirF = Vector3Scale(ab, 1.0f / dist);
    }

    Vector3 upHint = cfg->bendNormal;
    if (Vector3LengthSqr(upHint) < 1e-4f) {
        upHint = (Vector3){ 0.0f, 1.0f, 0.0f };
    } else {
        upHint = Vector3Normalize(upHint);
    }
    if (fabsf(Vector3DotProduct(dirF, upHint)) > 0.94f) {
        upHint = (fabsf(dirF.z) < 0.90f) ? (Vector3){ 0.0f, 0.0f, 1.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    }
    Vector3 dirR = Vector3Normalize(Vector3CrossProduct(upHint, dirF));
    Vector3 dirU = Vector3Normalize(Vector3CrossProduct(dirF, dirR));

    float bendAmpMeters = Clamp(dist * 0.145f, 0.22f, 2.20f) * cfg->bendAmp;
    float animT = inst->timer * cfg->flowSpeed;
    float front = (cfg->travelDuration <= 0.01f)
        ? 2.0f
        : (inst->frontTimer - 0.02f) / cfg->travelDuration;
    float head;
    if (cfg->style == VFX_QI_TRANSFER_STYLE_QI_WAVE) {
        float flightSec = fmaxf(cfg->travelDuration, 0.45f);
        float cycleDur = flightSec * 1.62f;
        if (!cfg->looping && cfg->duration <= cycleDur * 1.35f) {
            float uWave = Clamp(inst->timer / fmaxf(cfg->duration, 0.35f), 0.0f, 1.0f);
            head = uWave * 1.44f - 0.04f;
        } else {
            head = fmodf(animT / cycleDur, 1.0f) * 1.48f - 0.06f;
        }
        front = 2.0f;
    } else {
        head = fmodf(animT * 0.42f + 0.28f, 1.42f) - 0.16f;
    }

    float lifeEnv = 1.0f;
    if (cfg->looping) {
        lifeEnv = VR_Smoothstep(0.0f, 0.12f, inst->timer);
    } else {
        float dur = fmaxf(cfg->duration, 0.35f);
        float uLife = Clamp(inst->timer / dur, 0.0f, 1.0f);
        lifeEnv = VR_Smoothstep(0.0f, 0.05f, uLife) * (1.0f - VR_Smoothstep(0.86f, 1.0f, uLife));
    }
    if (inst->stopping) {
        float sf = 1.0f - Clamp(inst->stopTimer / VC_VQT_STOP_FADE_SEC, 0.0f, 1.0f);
        lifeEnv *= sf * sf;
    }

    float tubePad = cfg->radius * 1.95f + 0.14f;
    float xHalf, yMin, yMax;
    if (cfg->style == VFX_QI_TRANSFER_STYLE_DIRECT_BEAM) {
        xHalf = 0.26f * bendAmpMeters + tubePad;
        yMin  = -(0.22f * bendAmpMeters + tubePad);
        yMax  =   0.22f * bendAmpMeters + tubePad;
    } else if (cfg->style == VFX_QI_TRANSFER_STYLE_TWIN_HELIX) {
        float helixOrbit = 0.30f * bendAmpMeters + 0.56f * cfg->radius;
        xHalf = 0.36f * bendAmpMeters + helixOrbit + tubePad;
        yMin  = -(0.16f * bendAmpMeters + helixOrbit + tubePad);
        yMax  =   0.34f * bendAmpMeters + helixOrbit + tubePad;
    } else if (cfg->style == VFX_QI_TRANSFER_STYLE_ARC_SIPHON) {
        xHalf = 0.74f * bendAmpMeters + tubePad;
        yMin  = -(cfg->radius * 0.25f + tubePad);
        yMax  =   1.58f * bendAmpMeters + cfg->radius * 0.25f + tubePad;
    } else if (cfg->style == VFX_QI_TRANSFER_STYLE_QI_WAVE) {
        float wavePad = cfg->radius * 2.55f + 0.16f;
        xHalf = 0.32f * bendAmpMeters + wavePad;
        yMin  = -(0.10f * bendAmpMeters + wavePad);
        yMax  =   0.30f * bendAmpMeters + wavePad;
    } else {
        xHalf = 1.64f * bendAmpMeters + cfg->radius * 0.50f + tubePad;
        yMin  = -(0.20f * bendAmpMeters + cfg->radius * 0.25f + tubePad);
        yMax  =   0.50f * bendAmpMeters + cfg->radius * 0.25f + tubePad;
    }
    float zPad = cfg->radius * 0.75f + 0.08f;

    m->dirR          = dirR;
    m->dirU          = dirU;
    m->dirF          = dirF;
    m->dist          = dist;
    m->bendAmpMeters = bendAmpMeters;
    m->animT         = animT;
    m->front         = front;
    m->head          = head;
    m->lifeEnv       = lifeEnv;
    m->boxMin        = (Vector3){ -xHalf, yMin, -zPad };
    m->boxMax        = (Vector3){  xHalf, yMax,  dist + zPad };
}

static bool VQT_AnyNeedsRefraction(void)
{
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        const VC_VolumetricQiTransferInst *inst = &s_vqtInstances[i];
        if (!inst->active) continue;
        if (inst->config.refractionStrength > 0.005f && inst->intensity > 0.01f) {
            return true;
        }
    }
    return false;
}

static bool VQT_AnyVisible(void)
{
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        const VC_VolumetricQiTransferInst *inst = &s_vqtInstances[i];
        if (inst->active && inst->intensity > 0.005f) return true;
    }
    return false;
}

VFX_VolumetricQiTransferConfig VFX_VolumetricQiTransfer_DefaultConfig(void)
{
    return (VFX_VolumetricQiTransferConfig){
        .startPos           = { -2.8f, 1.35f, -0.8f },
        .endPos             = {  2.9f, 1.55f,  0.9f },
        .bendNormal         = {  0.0f, 0.0f,   0.0f },
        .style              = VFX_QI_TRANSFER_STYLE_SINUOUS,
        .palette            = VFX_QI_TRANSFER_PALETTE_DEMONIC_VOID,
        .radius             = 0.42f,
        .bendAmp            = 1.15f,
        .duration           = 4.20f,
        .travelDuration     = 0.42f,
        .flowSpeed          = 1.00f,
        .exposure           = 1.05f,
        .smokeDensity       = 0.45f,
        .turbulence         = 1.05f,
        .moteDensity        = 1.00f,
        .refractionStrength = 0.35f,
        .maxSteps           = 32,
        .adaptiveStep       = true,
        .looping            = false,
        .enableLight        = true,
        .seed               = 0u,
        .useCustomColors    = false,
        .colorA             = { 0.56f, 0.08f, 1.00f },
        .colorMid           = { 0.36f, 0.11f, 1.00f },
        .colorB             = { 0.03f, 0.62f, 1.00f },
        .colorCore          = { 0.96f, 0.91f, 1.00f },
        .colorSmoke         = { 0.022f, 0.010f, 0.044f }
    };
}

VFX_VolumetricQiTransferConfig *VFX_VolumetricQiTransfer_GetLiveConfig(void)
{
    if (!s_vqtLiveInit) {
        s_liveVolQiTransferConfig = VFX_VolumetricQiTransfer_DefaultConfig();
        s_vqtLiveInit = true;
    }
    return &s_liveVolQiTransferConfig;
}

int VFX_VolumetricQiTransfer_GetParams(VFX_VolumetricQiTransferConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Style", .group = "Qi Transfer", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->style,
        .minInt = 0, .maxInt = VFX_QI_TRANSFER_STYLE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vqtStyleNames, .enumCount = VFX_QI_TRANSFER_STYLE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Palette", .group = "Qi Transfer", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->palette,
        .minInt = 0, .maxInt = VFX_QI_TRANSFER_PALETTE_COUNT - 1,
        .stepFloat = 1.0f, .enumNames = k_vqtPaletteNames, .enumCount = VFX_QI_TRANSFER_PALETTE_COUNT
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->radius, .minFloat = 0.12f, .maxFloat = 1.20f, .stepFloat = 0.02f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Bend", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->bendAmp, .minFloat = 0.00f, .maxFloat = 2.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Duration", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->duration, .minFloat = 0.80f, .maxFloat = 10.00f, .stepFloat = 0.10f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Travel Time", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->travelDuration, .minFloat = 0.00f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Flow Speed", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->flowSpeed, .minFloat = 0.25f, .maxFloat = 3.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Exposure", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->exposure, .minFloat = 0.30f, .maxFloat = 1.80f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Smoke Density", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->smokeDensity, .minFloat = 0.00f, .maxFloat = 2.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Turbulence", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->turbulence, .minFloat = 0.20f, .maxFloat = 2.20f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Mote Density", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->moteDensity, .minFloat = 0.00f, .maxFloat = 2.00f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Refraction", .group = "Qi Transfer", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->refractionStrength, .minFloat = 0.00f, .maxFloat = 1.50f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Max Steps", .group = "Qi Transfer", .type = VFX_PARAM_INT,
        .valPtr = (void *)&cfg->maxSteps, .minInt = 16, .maxInt = 64, .stepFloat = 2.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Adaptive Step", .group = "Qi Transfer", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->adaptiveStep
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Dynamic Light", .group = "Qi Transfer", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->enableLight
    };
    return n;
}

static void VolumetricQiTransfer_EnsureShader(void)
{
    if (!s_vqtSh.tried) {
        s_vqtSh.tried = true;
        Shader sh = ResourceManager_LoadShader("core/shaders/volumetric_raymarch.vs",
                                               "core/shaders/volumetric_qi_transfer.fs");
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault()) {
            s_vqtSh.shader          = sh;
            s_vqtSh.locNoiseTex     = GetShaderLocation(sh, "texture0");
            s_vqtSh.locSceneTex     = GetShaderLocation(sh, "u_sceneTex");
            s_vqtSh.locDepthTex     = GetShaderLocation(sh, "u_depthTex");
            s_vqtSh.locOriginLen    = GetShaderLocation(sh, "u_originLen");
            s_vqtSh.locPhaseParams  = GetShaderLocation(sh, "u_phaseParams");
            s_vqtSh.locStyleParams  = GetShaderLocation(sh, "u_styleParams");
            s_vqtSh.locStreamParams = GetShaderLocation(sh, "u_streamParams");
            s_vqtSh.locFlowParams   = GetShaderLocation(sh, "u_flowParams");
            s_vqtSh.locBoxMin       = GetShaderLocation(sh, "u_boxMin");
            s_vqtSh.locBoxMax       = GetShaderLocation(sh, "u_boxMax");
            s_vqtSh.locEnvParams    = GetShaderLocation(sh, "u_envParams");
            s_vqtSh.locSeedParams   = GetShaderLocation(sh, "u_seedParams");
            s_vqtSh.locCamPos       = GetShaderLocation(sh, "u_camPos");
            s_vqtSh.locCamR         = GetShaderLocation(sh, "u_camR");
            s_vqtSh.locCamU         = GetShaderLocation(sh, "u_camU");
            s_vqtSh.locCamF         = GetShaderLocation(sh, "u_camF");
            s_vqtSh.locDirR         = GetShaderLocation(sh, "u_dirR");
            s_vqtSh.locDirU         = GetShaderLocation(sh, "u_dirU");
            s_vqtSh.locDirF         = GetShaderLocation(sh, "u_dirF");
            s_vqtSh.locColA         = GetShaderLocation(sh, "u_colA");
            s_vqtSh.locColMid       = GetShaderLocation(sh, "u_colMid");
            s_vqtSh.locColB         = GetShaderLocation(sh, "u_colB");
            s_vqtSh.locColCore      = GetShaderLocation(sh, "u_colCore");
            s_vqtSh.locColSmoke     = GetShaderLocation(sh, "u_colSmoke");
        }
    }
    VR_EnsureOverlayShader();
}

static int VQT_ResolveStepCount(int requestedSteps)
{
    int steps = requestedSteps;
    if (steps < 16) steps = 16;
    if (steps > 64) steps = 64;
    GfxQuality tier = GfxQuality_Get();
    if (tier == GFX_LOW && steps > 20) steps = 20;
    else if (tier == GFX_MED && steps > 26) steps = 26;
    return steps;
}

int VFX_ComposeVolumetricQiTransfer(const VFX_VolumetricQiTransferConfig *config)
{
    VFX_VolumetricQiTransferConfig cfg = config ? *config : VFX_VolumetricQiTransfer_DefaultConfig();
    if ((int)cfg.style < 0 || (int)cfg.style >= VFX_QI_TRANSFER_STYLE_COUNT) {
        cfg.style = VFX_QI_TRANSFER_STYLE_SINUOUS;
    }
    if ((int)cfg.palette < 0 || (int)cfg.palette >= VFX_QI_TRANSFER_PALETTE_COUNT) {
        cfg.palette = VFX_QI_TRANSFER_PALETTE_DEMONIC_VOID;
    }
    cfg.radius             = Clamp(cfg.radius, 0.08f, 2.00f);
    cfg.bendAmp            = Clamp(cfg.bendAmp, 0.0f, 2.50f);
    cfg.duration           = Clamp(cfg.duration, 0.35f, 30.0f);
    cfg.travelDuration     = Clamp(cfg.travelDuration, 0.0f, 6.0f);
    cfg.flowSpeed          = Clamp(cfg.flowSpeed, 0.15f, 4.0f);
    cfg.exposure           = Clamp(cfg.exposure, 0.20f, 2.50f);
    cfg.smokeDensity       = Clamp(cfg.smokeDensity, 0.0f, 3.00f);
    cfg.turbulence         = Clamp(cfg.turbulence, 0.20f, 2.50f);
    cfg.moteDensity        = Clamp(cfg.moteDensity, 0.0f, 2.00f);
    cfg.refractionStrength = Clamp(cfg.refractionStrength, 0.0f, 2.0f);
    if (cfg.maxSteps < 16) cfg.maxSteps = 32;
    if (cfg.maxSteps > 64) cfg.maxSteps = 64;

    int slot = -1;
    float oldestTimer = -1.0f;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (!s_vqtInstances[i].active) {
            slot = i;
            break;
        }
        if (s_vqtInstances[i].timer > oldestTimer) {
            oldestTimer = s_vqtInstances[i].timer;
            slot = i;
        }
    }
    if (slot < 0) slot = 0;

    VC_VolumetricQiTransferInst *inst = &s_vqtInstances[slot];
    inst->active     = true;
    inst->id         = s_vqtNextId++;
    if (s_vqtNextId <= 0) s_vqtNextId = 1;
    inst->config     = cfg;
    inst->timer      = 0.0f;
    inst->frontTimer = 0.0f;
    inst->intensity  = 1.0f;
    inst->stopping   = false;
    inst->stopTimer  = 0.0f;

    int alive = 0;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active) alive++;
    }
    s_vqtActiveCount = alive;
    SceneTargets_RequestDepth();
    if (VQT_AnyNeedsRefraction()) {
        SceneTargets_RequestSceneSnapshot();
    }
    return inst->id;
}

int VFX_ComposeVolumetricQiTransferSimple(Vector3 startPos, Vector3 endPos, VC_MaterialId mat,
                                          VFX_VolumetricQiTransferStyle style, float radius, float duration)
{
    VFX_VolumetricQiTransferConfig cfg = VFX_VolumetricQiTransfer_DefaultConfig();
    cfg.startPos = startPos;
    cfg.endPos   = endPos;
    cfg.palette  = VFX_VolumetricQiTransferPalette_FromMaterial(mat);
    cfg.style    = style;
    if (radius > 0.05f) cfg.radius = radius;
    if (duration <= 0.0f) {
        cfg.looping = true;
    } else {
        cfg.duration = duration;
        cfg.looping  = false;
    }
    return VFX_ComposeVolumetricQiTransfer(&cfg);
}

bool VFX_VolumetricQiTransfer_SetEndpoints(int handle, Vector3 startPos, Vector3 endPos)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active && s_vqtInstances[i].id == handle) {
            s_vqtInstances[i].config.startPos = startPos;
            s_vqtInstances[i].config.endPos   = endPos;
            return true;
        }
    }
    return false;
}

bool VFX_VolumetricQiTransfer_SetIntensity(int handle, float intensity01)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active && s_vqtInstances[i].id == handle) {
            s_vqtInstances[i].intensity = Clamp(intensity01, 0.0f, 3.0f);
            return true;
        }
    }
    return false;
}

void VFX_VolumetricQiTransfer_ReplayFront(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active && s_vqtInstances[i].id == handle) {
            s_vqtInstances[i].frontTimer = 0.0f;
            return;
        }
    }
}

void VFX_VolumetricQiTransfer_Stop(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active && s_vqtInstances[i].id == handle) {
            s_vqtInstances[i].stopping = true;
            return;
        }
    }
}

bool VFX_VolumetricQiTransfer_IsActive(int handle)
{
    if (handle <= 0) return false;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active && s_vqtInstances[i].id == handle) return true;
    }
    return false;
}

void VFX_KillVolumetricQiTransfer(int handle)
{
    if (handle <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        if (s_vqtInstances[i].active && s_vqtInstances[i].id == handle) {
            s_vqtInstances[i].active = false;
        }
        if (s_vqtInstances[i].active) alive++;
    }
    s_vqtActiveCount = alive;
}

void VFX_VolumetricQiTransfer_KillAll(void)
{
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        s_vqtInstances[i].active = false;
    }
    s_vqtActiveCount = 0;
    s_vqtPreparedThisFrame = false;
}

int VC_VolumetricQiTransfer_GetActiveCount(void)
{
    return s_vqtActiveCount;
}

void VC_VolumetricQiTransfer_Unload(void)
{
    VR_UnloadStarGlowAtlas();
    s_vqtPreparedThisFrame = false;
}

void VC_VolumetricQiTransfer_Update(float dt)
{
    if (s_vqtActiveCount <= 0) return;
    int alive = 0;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        VC_VolumetricQiTransferInst *inst = &s_vqtInstances[i];
        if (!inst->active) continue;

        inst->timer      += dt;
        inst->frontTimer += dt;
        if (inst->stopping) {
            inst->stopTimer += dt;
            if (inst->stopTimer >= VC_VQT_STOP_FADE_SEC) {
                inst->active = false;
                continue;
            }
        } else if (!inst->config.looping) {
            float dur = fmaxf(inst->config.duration, 0.35f);
            if (inst->timer >= dur) {
                inst->active = false;
                continue;
            }
        }

        if (inst->config.enableLight && inst->intensity > 0.05f) {
            VQT_Metrics m;
            VQT_ComputeMetrics(inst, &m);
            float gain = m.lifeEnv * inst->intensity;
            if (gain > 0.08f) {
                VQT_PaletteColors pal = VQT_ResolveColors(&inst->config);
                if (inst->config.style == VFX_QI_TRANSFER_STYLE_QI_WAVE) {
                    if (m.head >= 0.0f && m.head <= 1.02f) {
                        float uh = Clamp(m.head, 0.0f, 1.0f);
                        Vector2 spH = VQT_EvalSpineLocal(uh, &inst->config, &m);
                        Vector3 waveWorld = VQT_LocalToWorld(inst->config.startPos, &m, spH.x, spH.y, uh * m.dist);
                        Color waveCol = VR_ColorFromVec3(VQT_EvalHue(&pal, uh));
                        VFXLight_Spawn(waveWorld, waveCol, fmaxf(2.2f, inst->config.radius * 7.2f) * gain,
                                       0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
                    }
                } else {
                    // Single traveling/midpoint stream bounce light (no static endpoint bulbs)
                    float uL = (m.head >= 0.05f && m.head <= 0.95f) ? m.head : 0.50f;
                    Vector2 spL = VQT_EvalSpineLocal(uL, &inst->config, &m);
                    Vector3 midWorld = VQT_LocalToWorld(inst->config.startPos, &m, spL.x, spL.y, uL * m.dist);
                    Color midCol = VR_ColorFromVec3(VQT_EvalHue(&pal, uL));
                    VFXLight_Spawn(midWorld, midCol, fmaxf(2.0f, inst->config.radius * 6.8f) * gain,
                                   0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
                }
            }
        }
        alive++;
    }
    s_vqtActiveCount = alive;
    if (alive > 0 && VQT_AnyVisible()) {
        SceneTargets_RequestDepth();
        if (VQT_AnyNeedsRefraction()) {
            SceneTargets_RequestSceneSnapshot();
        }
    }
}

void VC_VolumetricQiTransfer_Draw3D(Camera3D cam)
{
    (void)cam;
    if (s_vqtActiveCount <= 0 || !VQT_AnyVisible()) return;
    SceneTargets_RequestDepth();
    if (VQT_AnyNeedsRefraction()) {
        SceneTargets_RequestSceneSnapshot();
    }
}

void VC_VolumetricQiTransfer_Prepare(Camera3D cam)
{
    (void)cam;
    s_vqtPreparedThisFrame = (s_vqtActiveCount > 0 && VQT_AnyVisible());
}

bool VC_VolumetricQiTransfer_HasPrepared(void)
{
    return s_vqtPreparedThisFrame;
}

static void VQT_DrawStreamMotes(const VC_VolumetricQiTransferInst *inst,
                                const VQT_Metrics *m,
                                const VQT_PaletteColors *pal,
                                Vector3 camR, Vector3 camU)
{
    const VFX_VolumetricQiTransferConfig *cfg = &inst->config;
    const float twoPi = 6.283185307f;
    float t = m->animT;
    float lifeGain = m->lifeEnv * inst->intensity;
    if (lifeGain <= 0.01f) return;

    Vector3 white = pal->colCore;
    bool isWave = (cfg->style == VFX_QI_TRANSFER_STYLE_QI_WAVE);

    // 1) True 3D Helical Sparkling Embers & 4-Point Diamond Stars along the curved stream/wake
    if (cfg->moteDensity > 0.02f) {
        GfxQuality tier = GfxQuality_Get();
        int baseMotes = isWave
            ? ((tier == GFX_LOW) ? 64 : ((tier == GFX_MED) ? 105 : 155))
            : ((tier == GFX_LOW) ? 105 : ((tier == GFX_MED) ? 175 : 265));
        int moteCount = (int)floorf((float)baseMotes * cfg->moteDensity + 0.5f);
        if (moteCount > 400) moteCount = 400;

        for (int j = 0; j < moteCount; j++) {
            int idx = ((j + 180) % VR_SPECK_COUNT) * 6;
            float a = s_vrSpecks[idx + 0];
            float b = s_vrSpecks[idx + 1];
            float c = s_vrSpecks[idx + 2];
            float v = s_vrSpecks[idx + 3];
            float q = s_vrSpecks[idx + 4];
            float l = s_vrSpecks[idx + 5];

            float u, wakeFade;
            if (isWave) {
                float localFrac = fmodf(b + t * (0.55f + 0.75f * a), 1.0f);
                u = m->head - localFrac * 0.44f;
                if (u < 0.0f || u > 1.0f) continue;
                wakeFade = VR_Smoothstep(0.0f, 0.12f, localFrac) * (1.0f - VR_Smoothstep(0.45f, 1.0f, localFrac));
                wakeFade *= VR_Smoothstep(-0.02f, 0.05f, m->head) * (1.0f - VR_Smoothstep(1.00f, 1.30f, m->head));
            } else {
                u = fmodf(b + t * (0.085f + 0.255f * a), 1.0f);
                if (u > m->front + 0.005f) continue;
                wakeFade = VR_Smoothstep(0.0f, 0.08f, u) * (1.0f - VR_Smoothstep(0.92f, 1.0f, u));
            }
            if (wakeFade <= 0.01f) continue;

            Vector2 sp0 = VQT_EvalSpineLocal(u, cfg, m);
            Vector2 sp1 = VQT_EvalSpineLocal(fminf(1.0f, u + 0.015f), cfg, m);

            float u2 = 2.0f * u - 1.0f;
            float u2_2 = u2 * u2;
            float env2 = fmaxf(0.0f, 1.0f - u2_2 * u2_2 * u2_2);
            float localR = isWave
                ? cfg->radius * (1.08f - 0.62f * Clamp((m->head - u) / 0.44f, 0.0f, 1.0f))
                : cfg->radius * (0.28f + 0.88f * env2);
            float spin = c * twoPi + u * (6.0f + 10.0f * v) - t * (1.1f + 0.70f * q);
            float radial = (0.18f + q * q * 1.48f) * localR;

            float lx = sp0.x + sinf(spin) * radial;
            float ly = sp0.y + cosf(spin) * radial;
            float lz = u * m->dist;
            Vector3 worldP = VQT_LocalToWorld(cfg->startPos, m, lx, ly, lz);

            Vector3 tanWorld = Vector3Subtract(
                VQT_LocalToWorld(cfg->startPos, m, sp1.x, sp1.y, fminf(1.0f, u + 0.015f) * m->dist),
                VQT_LocalToWorld(cfg->startPos, m, sp0.x, sp0.y, lz)
            );
            float screenTx = Vector3DotProduct(tanWorld, camR);
            float screenTy = Vector3DotProduct(tanWorld, camU);
            float rot = atan2f(screenTy, screenTx) + 0.42f * cosf(spin) * q;

            float duH = m->head - u;
            float surgeBoost = expf(-(duH * duH) * 110.0f);
            float twinkle = 0.32f + 0.72f * powf(0.5f + 0.5f * sinf(7.2f * c + t * (1.3f + 4.0f * v)), 3.0f);
            float alpha = twinkle * (0.62f + 0.55f * a) * wakeFade * lifeGain * (1.0f + 0.42f * surgeBoost);

            Vector3 moteCol = VR_Vec3Lerp(VQT_EvalHue(pal, u), white, 0.38f + 0.36f * surgeBoost);
            float sz = cfg->radius * (0.058f + 0.175f * l * l * l + 0.060f * surgeBoost);

            if ((j % 14) == 0) {
                VR_EmitQuadInPlane(worldP, camR, camU, sz * 3.4f, sz * 3.4f, t * 0.25f + v, 0, moteCol, alpha * 1.18f);
            } else {
                VR_EmitQuadInPlane(worldP, camR, camU, sz * (1.28f + 2.45f * v * v * v), sz * 0.68f, rot, 1, moteCol, alpha);
            }
        }
    }

    // 2) Traveling Surge / Chưởng Khí Leading Glint riding the 3D curve (purely along flight, never pinned to A/B)
    if (m->head >= 0.05f && m->head <= 0.95f && m->head <= m->front) {
        Vector2 spH = VQT_EvalSpineLocal(m->head, cfg, m);
        Vector3 headWorld = VQT_LocalToWorld(cfg->startPos, m, spH.x, spH.y, m->head * m->dist);
        Vector3 hCol = VR_Vec3Lerp(VQT_EvalHue(pal, m->head), white, 0.48f);
        float endF = VR_Smoothstep(0.05f, 0.14f, m->head) * (1.0f - VR_Smoothstep(0.86f, 0.95f, m->head));
        float hr = cfg->radius * (isWave ? 1.25f : 0.95f);
        VR_EmitQuadInPlane(headWorld, camR, camU, hr * 0.72f, hr * 0.72f, 0.25f * sinf(t), 0, hCol, (isWave ? 0.92f : 0.78f) * endF * lifeGain);
        VR_EmitQuadInPlane(headWorld, camR, camU, hr * (isWave ? 1.45f : 1.05f), hr * 0.028f, 0.0f, 1, white, 0.88f * endF * lifeGain);
    }
}

void VC_VolumetricQiTransfer_DrawRefraction(Camera3D cam)
{
    s_vqtPreparedThisFrame = false;
    if (s_vqtActiveCount <= 0) return;

    Texture2D noiseTex = VR_EnsureNoiseAtlas();
    Texture2D spriteAtlas = VR_EnsureStarGlowAtlas();
    VR_EnsureSpecks();
    VolumetricQiTransfer_EnsureShader();
    if (s_vqtSh.shader.id == 0 || noiseTex.id == 0) return;

    int   order[VC_VQT_MAX_INSTANCES];
    float distSq[VC_VQT_MAX_INSTANCES];
    int   visCount = 0;
    for (int i = 0; i < VC_VQT_MAX_INSTANCES; i++) {
        const VC_VolumetricQiTransferInst *inst = &s_vqtInstances[i];
        if (!inst->active || inst->intensity <= 0.005f) continue;
        Vector3 mid = Vector3Lerp(inst->config.startPos, inst->config.endPos, 0.5f);
        order[visCount]  = i;
        distSq[visCount] = Vector3DistanceSqr(cam.position, mid);
        visCount++;
    }
    if (visCount <= 0) return;

    for (int a = 1; a < visCount; a++) {
        int keyIdx = order[a];
        float keyD = distSq[a];
        int b = a - 1;
        while (b >= 0 && distSq[b] < keyD) {
            order[b + 1]  = order[b];
            distSq[b + 1] = distSq[b];
            b--;
        }
        order[b + 1]  = keyIdx;
        distSq[b + 1] = keyD;
    }

    Vector3 camR, camU, camF;
    VR_ComputeCameraBasis(cam, &camR, &camU, &camF);

    Texture2D sceneTex = SceneTargets_GetSceneSnapshotTexture();
    if (sceneTex.id == 0) sceneTex = SceneTargets_GetPostBackgroundLuma();
    Texture2D depthTex = SceneTargets_GetCurrentDepthTexture();
    if (depthTex.id == 0) depthTex = SceneTargets_GetDepthTexture();
    float hasScene = (sceneTex.id != 0) ? 1.0f : 0.0f;
    float hasDepth = (depthTex.id != 0) ? 1.0f : 0.0f;
    bool  hasRealSnapshot = (SceneTargets_GetSceneSnapshotTexture().id != 0);

    float sceneResX = (float)SceneTargets_GetWidth();
    float sceneResY = (float)SceneTargets_GetHeight();
    if (sceneResX < 1.0f) sceneResX = (float)GetScreenWidth();
    if (sceneResY < 1.0f) sceneResY = (float)GetScreenHeight();
    float frameIdx = (float)(s_vrFrameCounter++ & 0x3FFFu);

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;

    // Pass 1: Full-resolution 3D volumetric raymarch (pure stream / Chưởng Khí wave)
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    rlDisableDepthMask();
    BeginShaderMode(s_vqtSh.shader);

    if (s_vqtSh.locNoiseTex >= 0) SetShaderValueTexture(s_vqtSh.shader, s_vqtSh.locNoiseTex, noiseTex);
    if (s_vqtSh.locSceneTex >= 0) SetShaderValueTexture(s_vqtSh.shader, s_vqtSh.locSceneTex, (hasScene > 0.5f) ? sceneTex : noiseTex);
    if (s_vqtSh.locDepthTex >= 0) SetShaderValueTexture(s_vqtSh.shader, s_vqtSh.locDepthTex, (hasDepth > 0.5f) ? depthTex : noiseTex);
    if (s_vqtSh.locCamPos >= 0)   SetShaderValue(s_vqtSh.shader, s_vqtSh.locCamPos, &cam.position, SHADER_UNIFORM_VEC3);
    if (s_vqtSh.locCamR >= 0)     SetShaderValue(s_vqtSh.shader, s_vqtSh.locCamR,   &camR,         SHADER_UNIFORM_VEC3);
    if (s_vqtSh.locCamU >= 0)     SetShaderValue(s_vqtSh.shader, s_vqtSh.locCamU,   &camU,         SHADER_UNIFORM_VEC3);
    if (s_vqtSh.locCamF >= 0)     SetShaderValue(s_vqtSh.shader, s_vqtSh.locCamF,   &camF,         SHADER_UNIFORM_VEC3);

    float envParams[4] = { hasScene, sceneResX, sceneResY, hasDepth };
    if (s_vqtSh.locEnvParams >= 0) SetShaderValue(s_vqtSh.shader, s_vqtSh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

    for (int k = 0; k < visCount; k++) {
        const VC_VolumetricQiTransferInst *inst = &s_vqtInstances[order[k]];
        const VFX_VolumetricQiTransferConfig *cfg = &inst->config;
        VQT_Metrics m;
        VQT_ComputeMetrics(inst, &m);
        if (m.lifeEnv <= 0.002f) continue;

        int steps = VQT_ResolveStepCount(cfg->maxSteps);
        VQT_PaletteColors pal = VQT_ResolveColors(cfg);
        Vector3 seedOff = VR_SeedOffset(cfg->seed);

        float originLen[4]    = { cfg->startPos.x, cfg->startPos.y, cfg->startPos.z, m.dist };
        float phaseParams[4]  = { m.animT, frameIdx, (float)steps, cfg->adaptiveStep ? 1.0f : 0.0f };
        float styleParams[4]  = { cfg->exposure, cfg->smokeDensity, cfg->turbulence,
                                  hasRealSnapshot ? cfg->refractionStrength : 0.0f };
        float streamParams[4] = { cfg->radius, m.bendAmpMeters, (float)cfg->style, 0.0f };
        float flowParams[4]   = { m.front, m.head, m.lifeEnv, inst->intensity };
        float boxMin[4]       = { m.boxMin.x, m.boxMin.y, m.boxMin.z, 0.0f };
        float boxMax[4]       = { m.boxMax.x, m.boxMax.y, m.boxMax.z, cfg->flowSpeed };
        float seedParams[4]   = { seedOff.x, seedOff.y, seedOff.z, hasRealSnapshot ? 1.0f : 0.0f };

        if (s_vqtSh.locOriginLen >= 0)    SetShaderValue(s_vqtSh.shader, s_vqtSh.locOriginLen,    originLen,     SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locPhaseParams >= 0)  SetShaderValue(s_vqtSh.shader, s_vqtSh.locPhaseParams,  phaseParams,   SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locStyleParams >= 0)  SetShaderValue(s_vqtSh.shader, s_vqtSh.locStyleParams,  styleParams,   SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locStreamParams >= 0) SetShaderValue(s_vqtSh.shader, s_vqtSh.locStreamParams, streamParams,  SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locFlowParams >= 0)   SetShaderValue(s_vqtSh.shader, s_vqtSh.locFlowParams,   flowParams,    SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locBoxMin >= 0)       SetShaderValue(s_vqtSh.shader, s_vqtSh.locBoxMin,       boxMin,        SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locBoxMax >= 0)       SetShaderValue(s_vqtSh.shader, s_vqtSh.locBoxMax,       boxMax,        SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locSeedParams >= 0)   SetShaderValue(s_vqtSh.shader, s_vqtSh.locSeedParams,   seedParams,    SHADER_UNIFORM_VEC4);
        if (s_vqtSh.locDirR >= 0)         SetShaderValue(s_vqtSh.shader, s_vqtSh.locDirR,         &m.dirR,       SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locDirU >= 0)         SetShaderValue(s_vqtSh.shader, s_vqtSh.locDirU,         &m.dirU,       SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locDirF >= 0)         SetShaderValue(s_vqtSh.shader, s_vqtSh.locDirF,         &m.dirF,       SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locColA >= 0)         SetShaderValue(s_vqtSh.shader, s_vqtSh.locColA,         &pal.colA,     SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locColMid >= 0)       SetShaderValue(s_vqtSh.shader, s_vqtSh.locColMid,       &pal.colMid,   SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locColB >= 0)         SetShaderValue(s_vqtSh.shader, s_vqtSh.locColB,         &pal.colB,     SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locColCore >= 0)      SetShaderValue(s_vqtSh.shader, s_vqtSh.locColCore,      &pal.colCore,  SHADER_UNIFORM_VEC3);
        if (s_vqtSh.locColSmoke >= 0)     SetShaderValue(s_vqtSh.shader, s_vqtSh.locColSmoke,     &pal.colSmoke, SHADER_UNIFORM_VEC3);

        rlSetTexture(noiseTex.id);
        VR_EmitOrientedBoundingBox(cfg->startPos, m.dirR, m.dirU, m.dirF, m.boxMin, m.boxMax);
        rlDrawRenderBatchActive();
    }

    rlSetTexture(0);
    EndShaderMode();

    // Pass 2: Batched 3D helical sparkling embers & 4-point diamond stars along stream
    if (s_vrOverlaySh.shader.id != 0 && spriteAtlas.id != 0) {
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDisableDepthTest();
        rlDisableDepthMask();
        BeginShaderMode(s_vrOverlaySh.shader);

        if (s_vrOverlaySh.locAtlasTex >= 0) SetShaderValueTexture(s_vrOverlaySh.shader, s_vrOverlaySh.locAtlasTex, spriteAtlas);
        if (s_vrOverlaySh.locSceneTex >= 0) SetShaderValueTexture(s_vrOverlaySh.shader, s_vrOverlaySh.locSceneTex, (hasScene > 0.5f) ? sceneTex : spriteAtlas);
        if (s_vrOverlaySh.locDepthTex >= 0) SetShaderValueTexture(s_vrOverlaySh.shader, s_vrOverlaySh.locDepthTex, (hasDepth > 0.5f) ? depthTex : spriteAtlas);
        if (s_vrOverlaySh.locEnvParams >= 0) SetShaderValue(s_vrOverlaySh.shader, s_vrOverlaySh.locEnvParams, envParams, SHADER_UNIFORM_VEC4);

        for (int k = 0; k < visCount; k++) {
            const VC_VolumetricQiTransferInst *inst = &s_vqtInstances[order[k]];
            const VFX_VolumetricQiTransferConfig *cfg = &inst->config;
            if (cfg->moteDensity <= 0.02f) continue;

            VQT_Metrics m;
            VQT_ComputeMetrics(inst, &m);
            if (m.lifeEnv <= 0.002f) continue;

            VQT_PaletteColors pal = VQT_ResolveColors(cfg);
            float overlayParams[4] = { cfg->exposure, 1.85f, 1.0f, 0.0f };
            if (s_vrOverlaySh.locOverlayParams >= 0) SetShaderValue(s_vrOverlaySh.shader, s_vrOverlaySh.locOverlayParams, overlayParams, SHADER_UNIFORM_VEC4);
            if (s_vrOverlaySh.locColSmoke >= 0)      SetShaderValue(s_vrOverlaySh.shader, s_vrOverlaySh.locColSmoke,      &pal.colSmoke, SHADER_UNIFORM_VEC3);

            rlSetTexture(spriteAtlas.id);
            rlBegin(RL_QUADS);
            VQT_DrawStreamMotes(inst, &m, &pal, camR, camU);
            rlEnd();
            rlDrawRenderBatchActive();
        }

        rlSetTexture(0);
        EndShaderMode();
    }

    rlSetCullFace(RL_CULL_FACE_BACK);
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

#endif // VC_VOLUMETRIC_QI_TRANSFER_INL
