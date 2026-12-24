// vc_metal_ten_rings.inl — Thập Hoàn Vũ Điệu (Ten Luminous Metal Rings)
// Included once via metal/metal.inl -> visual_composer.c
//
// Ported from "Thập hoàn: vũ điệu vòng sáng" WebGL2 demo into 3D Vulkan-safe,
// bright-background-compliant Wuxing VFX:
//   - 10 dynamic rings with dark forged carrier + Gaussian corona + blazing core
//   - Outer harmonic jitter filament ring matching sin(t*7+ph)*sin(t*3-ph*1.7)
//   - Connecting energy chain arcs in Whip mode, twin inward spirals in Gale mode
//   - Per-instance static velocity-stretched spark pool (zero malloc/free)
//   - 7 choreographies: FOREARM, WHIP, BARRAGE, SLAM, SCATTER, AEGIS, GALE
//   - 3 palettes: LAM_NGAN (azure-steel), HOANG_KIM (imperial bronze-gold), HAN_THIET (silver)

#ifndef VC_METAL_TEN_RINGS_INL
#define VC_METAL_TEN_RINGS_INL

#ifndef PI
#define PI 3.1415926535f
#endif

#define VC_TR_RING_COUNT   10
#define VC_TR_RING_SEGS    48
#define VC_TR_ARC_SEGS     8
#define VC_TR_MAX_INST     12
#define VC_TR_MAX_SPARKS   72

typedef struct {
    Vector3 body;   /* Dark forged carrier for bright-bg darken% */
    Vector3 mid;    /* Primary luminous aura color */
    Vector3 core;   /* Razor incandescent inner spine */
    VC_MaterialId mat;
} VC_TR_Palette;

static const VC_TR_Palette k_trPalettes[VFX_TEN_RINGS_PRESET_COUNT] = {
    [VFX_TEN_RINGS_HOLY] = {
        { 0.135f, 0.078f, 0.022f },   /* burnished bronze-amber carrier (matches VC_MAT_HOLY ink) */
        { 1.000f, 0.700f, 0.170f },   /* imperial gold glow */
        { 1.000f, 0.965f, 0.800f },   /* warm white-gold spine */
        VC_MAT_HOLY
    },
    [VFX_TEN_RINGS_LAM_NGAN] = {
        { 0.032f, 0.062f, 0.145f },
        { 0.120f, 0.500f, 1.000f },
        { 0.900f, 0.965f, 1.000f },
        VC_MAT_METAL
    },
    [VFX_TEN_RINGS_HOANG_KIM] = {
        { 0.145f, 0.075f, 0.022f },
        { 1.000f, 0.520f, 0.080f },
        { 1.000f, 0.945f, 0.680f },
        VC_MAT_METAL
    },
    [VFX_TEN_RINGS_HAN_THIET] = {
        { 0.048f, 0.058f, 0.078f },
        { 0.540f, 0.740f, 0.900f },
        { 0.950f, 0.980f, 1.000f },
        VC_MAT_METAL
    }
};

static const char *const k_trPresetNames[VFX_TEN_RINGS_PRESET_COUNT] = {
    "HOLY (IMPERIAL GOLD)",
    "LAM NGAN (AZURE STEEL)",
    "HOANG KIM (BRASS GOLD)",
    "HAN THIET (FORGED SILVER)"
};

static const char *const k_trModeNames[VFX_TEN_RINGS_MODE_COUNT] = {
    "THIET TY (FOREARM)",
    "LONG TIEN (WHIP)",
    "LIEN HOAN (BARRAGE)",
    "CHAN DIA (SLAM)",
    "BAO PHA (SCATTER)",
    "HO THUAN (AEGIS)",
    "THAI CUC PHONG (GALE)"
};

typedef struct {
    Shader shader;
    int pass, phase, body, mid, core;
} VC_TR_Shader;

static VC_TR_Shader s_trShader = {0};
static bool         s_trShaderTried = false;

static VFX_TenRingsConfig s_trLiveCfg;
static bool               s_trLiveInit = false;

typedef struct {
    Vector3 pos;
    Vector3 vel;
    float   life;
    float   maxLife;
    float   gravity;
} VC_TR_Spark;

typedef struct {
    Vector3 center;
    Vector3 normal;
    float   radius;
    float   halfW;
    float   alpha;
    float   jitter;
} VC_TR_RingState;

typedef struct {
    bool    active;
    int     id;
    VFX_TenRingsConfig cfg;
    Vector3 origin;
    Vector3 forward;
    bool    hasAnchors;
    Vector3 rElbow, rHand, lElbow, lHand;
    float   elapsed;
    float   duration;
    bool    stopping;
    float   fadeTimer;
    float   burstFlash;
    Vector3 burstPos;
    unsigned int rng;
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    bool    ringsInit;
    VC_TR_Spark sparks[VC_TR_MAX_SPARKS];
    int     sparkCount;
    bool    slamBurstDone;
    bool    scatterBurstDone;
} VC_TR_Inst;

static VC_TR_Inst s_trPool[VC_TR_MAX_INST];
static int        s_trNextId = 1;

static void TR_InitShader(void)
{
    if (s_trShaderTried) return;
    s_trShaderTried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/ten_rings.vs",
                                           "core/shaders/ten_rings.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return;
    s_trShader = (VC_TR_Shader){
        .shader = sh,
        .pass   = GetShaderLocation(sh, "u_pass"),
        .phase  = GetShaderLocation(sh, "u_phase"),
        .body   = GetShaderLocation(sh, "u_body"),
        .mid    = GetShaderLocation(sh, "u_mid"),
        .core   = GetShaderLocation(sh, "u_core")
    };
}

static VFX_TenRingsPreset TR_ValidPreset(VFX_TenRingsPreset p)
{
    return ((unsigned int)p < VFX_TEN_RINGS_PRESET_COUNT) ? p : VFX_TEN_RINGS_HOLY;
}

static VFX_TenRingsMode TR_ValidMode(VFX_TenRingsMode m)
{
    return ((unsigned int)m < VFX_TEN_RINGS_MODE_COUNT) ? m : VFX_TEN_RINGS_MODE_WHIP;
}

const char *VFX_TenRingsPreset_Name(VFX_TenRingsPreset preset)
{
    return k_trPresetNames[TR_ValidPreset(preset)];
}

const char *VFX_TenRingsMode_Name(VFX_TenRingsMode mode)
{
    return k_trModeNames[TR_ValidMode(mode)];
}

VFX_TenRingsConfig VFX_TenRings_DefaultConfig(VFX_TenRingsMode mode, VFX_TenRingsPreset preset)
{
    return (VFX_TenRingsConfig){
        .mode        = TR_ValidMode(mode),
        .preset      = TR_ValidPreset(preset),
        .radiusScale = 1.0f,
        .range       = 5.2f,
        .duration    = 1.25f,
        .intensity   = 1.15f,
        .bloomBoost  = 1.15f,
        .showArcs    = true,
        .seed        = 0.0f
    };
}

VFX_TenRingsConfig *VFX_TenRings_GetLiveConfig(void)
{
    if (!s_trLiveInit) {
        s_trLiveCfg = VFX_TenRings_DefaultConfig(VFX_TEN_RINGS_MODE_WHIP, VFX_TEN_RINGS_HOLY);
        s_trLiveCfg.duration = 2.0f;
        s_trLiveInit = true;
    }
    return &s_trLiveCfg;
}

int VFX_TenRings_GetParams(VFX_TenRingsConfig *cfg, VFX_ParamDef *out, int maxCount)
{
    if (!cfg || !out || maxCount <= 0) return 0;
    int n = 0;
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Mode", .group = "Ten Rings", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->mode,
        .enumNames = (const char *const *)k_trModeNames,
        .enumCount = VFX_TEN_RINGS_MODE_COUNT,
        .minInt = 0, .maxInt = VFX_TEN_RINGS_MODE_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Ten Rings", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->preset,
        .enumNames = (const char *const *)k_trPresetNames,
        .enumCount = VFX_TEN_RINGS_PRESET_COUNT,
        .minInt = 0, .maxInt = VFX_TEN_RINGS_PRESET_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Range", .group = "Ten Rings", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->range, .minFloat = 1.5f, .maxFloat = 12.0f, .stepFloat = 0.25f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Scale", .group = "Ten Rings", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->radiusScale, .minFloat = 0.5f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Ten Rings", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->intensity, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    return n;
}

static float TR_Smooth01(float x)
{
    x = Clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

static float TR_Rand01(unsigned int *state)
{
    unsigned int x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (float)(x & 0x00FFFFFFu) / 16777216.0f;
}

static float TR_HashSigned(unsigned int seed)
{
    seed = (seed ^ 61u) ^ (seed >> 16);
    seed *= 9u;
    seed = seed ^ (seed >> 4);
    seed *= 0x27d4eb2du;
    seed = seed ^ (seed >> 15);
    return (float)(seed & 0xFFFFu) / 32767.5f - 1.0f;
}

static Vector3 TR_FlatForward(Vector3 f)
{
    f.y = 0.0f;
    float ls = f.x * f.x + f.z * f.z;
    if (ls < 1e-6f) return (Vector3){ 0.0f, 0.0f, 1.0f };
    float inv = 1.0f / sqrtf(ls);
    return (Vector3){ f.x * inv, 0.0f, f.z * inv };
}

static Vector3 TR_SafeNorm(Vector3 v, Vector3 fallback)
{
    float ls = Vector3LengthSqr(v);
    if (ls < 1e-6f) return fallback;
    return Vector3Scale(v, 1.0f / sqrtf(ls));
}

static void TR_SpawnSpark(VC_TR_Inst *inst, Vector3 pos, Vector3 vel, float life, float gravity)
{
    if (!inst || inst->sparkCount >= VC_TR_MAX_SPARKS) return;
    VC_TR_Spark *s = &inst->sparks[inst->sparkCount++];
    s->pos = pos;
    s->vel = vel;
    s->life = life;
    s->maxLife = fmaxf(0.05f, life);
    s->gravity = gravity;
}

static void TR_BurstSparks(VC_TR_Inst *inst, Vector3 pos, int count, float speed, float gravity)
{
    for (int i = 0; i < count; i++) {
        float th = TR_Rand01(&inst->rng) * 2.0f * PI;
        float ph = (TR_Rand01(&inst->rng) - 0.35f) * PI * 0.85f;
        float sp = speed * (0.28f + 0.82f * TR_Rand01(&inst->rng));
        Vector3 v = {
            cosf(th) * cosf(ph) * sp,
            sinf(ph) * sp + speed * 0.25f,
            sinf(th) * cosf(ph) * sp
        };
        TR_SpawnSpark(inst, pos, v, 0.24f + 0.42f * TR_Rand01(&inst->rng), gravity);
    }
}

/* Computes the target pose of all 10 rings at normalized progress t01 in [0..1]. */
static void TR_EvalRings(const VFX_TenRingsConfig *cfg, Vector3 origin, Vector3 forward,
                         bool hasAnchors, Vector3 rE, Vector3 rH, Vector3 lE, Vector3 lH,
                         float t01, float age, VC_TR_RingState out[VC_TR_RING_COUNT])
{
    Vector3 fwd = TR_FlatForward(forward);
    Vector3 up  = { 0.0f, 1.0f, 0.0f };
    Vector3 rgt = { fwd.z, 0.0f, -fwd.x };
    float sc = Clamp(isfinite(cfg->radiusScale) ? cfg->radiusScale : 1.0f, 0.4f, 3.0f);
    float range = Clamp(isfinite(cfg->range) ? cfg->range : 5.2f, 1.2f, 14.0f);
    float gndY = VFX_GroundHeightFromMap(origin.x, origin.z, NULL);

    if (!hasAnchors) {
        rE = Vector3Add(origin, Vector3Add(Vector3Scale(rgt,  0.34f), (Vector3){ 0.0f, 1.08f, 0.0f }));
        rH = Vector3Add(origin, Vector3Add(Vector3Scale(rgt,  0.30f), Vector3Add(Vector3Scale(fwd, 0.44f), (Vector3){ 0.0f, 1.02f, 0.0f })));
        lE = Vector3Add(origin, Vector3Add(Vector3Scale(rgt, -0.34f), (Vector3){ 0.0f, 1.08f, 0.0f }));
        lH = Vector3Add(origin, Vector3Add(Vector3Scale(rgt, -0.30f), Vector3Add(Vector3Scale(fwd, 0.44f), (Vector3){ 0.0f, 1.02f, 0.0f })));
    }
    Vector3 chest = { origin.x, origin.y + 1.06f, origin.z };
    Vector3 rAxis = TR_SafeNorm(Vector3Subtract(rH, rE), fwd);
    Vector3 lAxis = TR_SafeNorm(Vector3Subtract(lH, lE), fwd);

    float env = TR_Smooth01(t01 / 0.10f) * (1.0f - TR_Smooth01((t01 - 0.86f) / 0.14f));
    VFX_TenRingsMode mode = TR_ValidMode(cfg->mode);

    for (int i = 0; i < VC_TR_RING_COUNT; i++) {
        int side = (i < 5) ? 0 : 1;
        int j = i % 5;
        Vector3 e = side ? lE : rE;
        Vector3 h = side ? lH : rH;
        Vector3 ax = side ? lAxis : rAxis;
        bool worn = (mode == VFX_TEN_RINGS_MODE_FOREARM && cfg->persistent);
        float uArm = worn ? (0.34f + (float)j * 0.145f) : (0.08f + (float)j * 0.21f);

        VC_TR_RingState rs = {
            .center = Vector3Lerp(e, h, uArm),
            .normal = ax,
            .radius = (worn ? (0.086f + 0.006f * sinf(age * 6.0f - (float)j * 1.1f))
                            : (0.115f + 0.016f * sinf(age * 10.0f - (float)j * 1.4f))) * sc,
            .halfW  = (worn ? 0.026f : 0.044f) * sc,
            .alpha  = worn ? 1.0f : env,
            .jitter = (worn ? 0.010f : 0.022f) * sc
        };

        switch (mode) {
            case VFX_TEN_RINGS_MODE_FOREARM: {
                if (!worn) {
                    /* Tight forearm shock-rings pulsing forward on 2-beat punch */
                    float pulse = 0.5f + 0.5f * sinf(t01 * 2.0f * PI * 2.0f - (float)j * 0.7f);
                    rs.radius *= (0.95f + 0.38f * pulse);
                    rs.halfW  *= (1.00f + 0.25f * pulse);
                }
                break;
            }
            case VFX_TEN_RINGS_MODE_WHIP: {
                /* Long tiên: 10 rings threaded along ONE continuous whip cord spinning ~3 full revolutions */
                float waveEnv = TR_Smooth01(t01 / 0.14f) * (1.0f - TR_Smooth01((t01 - 0.84f) / 0.16f));
                float lag = Clamp(t01 - (float)i * 0.020f, 0.0f, 1.0f);
                float baseAng = atan2f(fwd.z, fwd.x);
                float theta = baseAng + lag * (2.85f * 2.0f * PI);
                float dist = (0.36f + (float)i * (range / 9.5f)) * waveEnv;
                Vector3 dir = { cosf(theta), 0.0f, sinf(theta) };
                float arcLift = sinf(theta) * 0.28f * waveEnv + sinf((float)i * 0.55f + age * 8.0f) * 0.10f;
                Vector3 wp = Vector3Add(rH, Vector3Scale(dir, dist));
                wp.y = fmaxf(gndY + 0.26f, wp.y + arcLift);
                rs.center = wp;
                rs.normal = dir; /* Thread the whip cord straight through the ring centers */
                rs.radius = (0.14f + (float)i * 0.017f) * sc * (0.85f + 0.30f * waveEnv);
                rs.halfW  = (0.046f + (float)i * 0.002f) * sc;
                rs.jitter = 0.028f * sc;
                break;
            }
            case VFX_TEN_RINGS_MODE_BARRAGE: {
                /* WebGL mode 3 (Liên hoàn): alternating R/L figure-S launched rings */
                float stagger = (float)i * 0.055f;
                float u = Clamp((t01 - stagger) / 0.46f, 0.0f, 1.0f);
                if (u > 0.0f && u < 1.0f) {
                    float sgn = (i & 1) ? 1.0f : -1.0f;
                    float travel = sinf(u * PI) * range;
                    float sway = sinf(u * 2.0f * PI) * 0.58f * sgn;
                    float lift = sinf(u * PI) * 0.22f * ((i % 3) - 1);
                    rs.center = Vector3Add(h, Vector3Add(Vector3Scale(fwd, travel),
                               Vector3Add(Vector3Scale(rgt, sway), (Vector3){ 0.0f, lift, 0.0f })));
                    rs.normal = TR_SafeNorm(Vector3Add(fwd, Vector3Scale(rgt, cosf(u * 2.0f * PI) * 0.35f * sgn)), fwd);
                    rs.radius = 0.24f * sc;
                    rs.halfW  = 0.052f * sc;
                    rs.alpha  = sinf(u * PI) * 1.15f;
                    rs.alpha  = Clamp(rs.alpha, 0.0f, 1.0f);
                    rs.jitter = 0.028f * sc;
                }
                break;
            }
            case VFX_TEN_RINGS_MODE_SLAM: {
                /* WebGL mode 4 (Chấn địa): stack overhead -> slam -> 10 concentric floor rings */
                Vector3 impact = Vector3Add(origin, Vector3Scale(fwd, 1.10f));
                impact.y = gndY + 0.08f;
                if (t01 < 0.50f) {
                    float liftU = TR_Smooth01(t01 / 0.38f);
                    float tremble = 0.05f * sinf(age * 28.0f + (float)i * 1.3f) * liftU;
                    rs.center = (Vector3){
                        (rH.x + lH.x) * 0.5f + rgt.x * tremble,
                        fmaxf(rH.y, lH.y) + 0.32f + (float)i * 0.13f * liftU,
                        (rH.z + lH.z) * 0.5f + rgt.z * tremble
                    };
                    rs.normal = TR_SafeNorm((Vector3){ sinf(age * 11.0f + (float)i * 0.6f) * 0.22f, 1.0f,
                                                       cosf(age * 9.0f + (float)i * 0.5f) * 0.16f }, up);
                    rs.radius = 0.34f * sc;
                    rs.halfW  = 0.048f * sc;
                    rs.jitter = 0.032f * sc;
                } else {
                    float expU = TR_Smooth01((t01 - 0.50f) / 0.30f);
                    float rFloor = (0.38f + expU * (float)(i + 1) * (range * 0.072f)) * sc;
                    float ry = VFX_GroundHeightFromMap(impact.x, impact.z, NULL) + 0.06f + 0.014f * (float)(i % 4);
                    rs.center = (Vector3){ impact.x, fminf(ry, gndY + 0.24f), impact.z };
                    rs.normal = up;
                    rs.radius = rFloor;
                    rs.halfW  = (0.072f - 0.002f * (float)i) * sc;
                    rs.alpha  = 1.0f - TR_Smooth01((t01 - 0.78f) / 0.22f);
                    rs.jitter = 0.025f * sc * (1.0f - 0.4f * expU);
                }
                break;
            }
            case VFX_TEN_RINGS_MODE_SCATTER: {
                /* Coil -> 360° radial scatter -> magnetic RETURN: rings spiral back onto both wrists */
                if (t01 < 0.23f) {
                    float cu = TR_Smooth01(t01 / 0.23f);
                    float ang = (float)i * (2.0f * PI / 10.0f) + age * 8.0f;
                    float r = Lerp(0.85f, 0.36f, cu) * sc;
                    rs.center = Vector3Add(chest, Vector3Add(Vector3Scale(rgt, cosf(ang) * r),
                                (Vector3){ 0.0f, sinf(ang) * r * 0.55f, 0.0f }));
                    rs.center = Vector3Add(rs.center, Vector3Scale(fwd, 0.70f * cu));
                    rs.normal = TR_SafeNorm((Vector3){ cosf(ang), 0.35f, sinf(ang) }, fwd);
                    rs.radius = 0.20f * sc;
                    rs.halfW  = 0.048f * sc;
                } else {
                    float bu = TR_Smooth01((t01 - 0.23f) / 0.32f);
                    float ease = 1.0f - powf(1.0f - bu, 2.4f);
                    float ang = (float)i * (2.0f * PI / 10.0f) + 0.31f;
                    Vector3 radDir = { cosf(ang), 0.14f * sinf((float)i * 2.1f), sinf(ang) };
                    radDir = TR_SafeNorm(radDir, fwd);
                    Vector3 outPos = Vector3Add(chest, Vector3Scale(radDir, range * 0.78f * ease));
                    outPos.y = fmaxf(gndY + 0.30f, outPos.y);
                    Vector3 outNormal = TR_SafeNorm(Vector3Add(radDir, (Vector3){ 0.0f, 0.55f * cosf((float)i + age * 4.0f), 0.0f }), up);
                    float outRadius = (0.28f + 0.44f * ease) * sc;
                    float outHalfW  = (0.068f - 0.022f * bu) * sc;

                    float ru = TR_Smooth01((t01 - 0.56f) / 0.32f);   /* 0 = scatter apex, 1 = caught on wrist */
                    if (ru <= 0.0f) {
                        rs.center = outPos; rs.normal = outNormal;
                        rs.radius = outRadius; rs.halfW = outHalfW;
                        rs.jitter = 0.045f * sc * (1.0f - bu * 0.5f);
                    } else {
                        Vector3 wrist = Vector3Lerp(e, h, 0.34f + (float)j * 0.145f);
                        Vector3 swirl = Vector3Scale(TR_SafeNorm(Vector3CrossProduct(radDir, up), rgt),
                                                     sinf(ru * PI) * 0.85f * sc * ((i & 1) ? 1.0f : -1.0f));
                        rs.center = Vector3Add(Vector3Lerp(outPos, wrist, ru), swirl);
                        rs.normal = TR_SafeNorm(Vector3Lerp(outNormal, ax, ru), ax);
                        rs.radius = Lerp(outRadius, 0.086f * sc, ru);
                        rs.halfW  = Lerp(outHalfW, 0.026f * sc, ru);
                        rs.jitter = Lerp(0.0225f * sc, 0.010f * sc, ru);
                    }
                    rs.alpha = 1.0f;   /* ends exactly as the worn wrist rings: seamless hand-off */
                }
                break;
            }
            case VFX_TEN_RINGS_MODE_AEGIS: {
                /* Hộ thuẫn: one standing holy rune-circle shield; the 10 rings orbit just BEHIND it */
                Vector3 wallCenter = Vector3Add(chest, Vector3Scale(fwd, 0.92f));
                float ang = (float)i * (2.0f * PI / 10.0f) + age * 1.4f;
                float rOrb = 0.80f * sc;
                rs.center = Vector3Add(Vector3Subtract(wallCenter, Vector3Scale(fwd, 0.24f)),
                            Vector3Add(Vector3Scale(rgt, cosf(ang) * rOrb),
                                       (Vector3){ 0.0f, sinf(ang) * rOrb, 0.0f }));
                rs.normal = fwd;
                rs.radius = 0.15f * sc;
                rs.halfW  = 0.034f * sc;
                rs.jitter = 0.014f * sc;
                break;
            }
            case VFX_TEN_RINGS_MODE_GALE: {
                /* WebGL mode 5 (Thái cực phong): 5+5 counter-rotating tilted torso rings */
                float d = (i < 5) ? 1.0f : -1.0f;
                float ang = d * (age * 2.5f + (float)j * (2.0f * PI / 5.0f)) + (d < 0.0f ? 0.6283f : 0.0f);
                float rOrb = 1.18f * sc;
                rs.center = Vector3Add(chest,
                            (Vector3){ cosf(ang) * rOrb,
                                       0.22f * sinf(ang) * d + 0.14f * cosf(ang * 2.0f) * d,
                                       sinf(ang) * rOrb });
                rs.normal = TR_SafeNorm((Vector3){ sinf(ang) * 0.55f * d, 1.0f, cosf(ang) * 0.55f * d }, up);
                rs.radius = 0.22f * sc;
                rs.halfW  = 0.044f * sc;
                rs.jitter = 0.022f * sc;
                break;
            }
            default:
                break;
        }
        out[i] = rs;
    }
}

/* Emits one camera-facing cylindrical band around a 3D circle. */
static void TR_EmitRingBand(Vector3 center, Vector3 normal, float radius, float halfW,
                            float jitter, float phase, float isJitter,
                            unsigned char seedByte, unsigned char alphaByte, Camera3D cam)
{
    if (radius <= 0.01f || halfW <= 0.002f || alphaByte == 0) return;
    Vector3 u, v;
    VC_PlaneFrame(TR_SafeNorm(normal, (Vector3){ 0.0f, 1.0f, 0.0f }), &u, &v);
    unsigned char jByte = (isJitter > 0.5f) ? 255 : 0;

    Vector3 prevL = {0}, prevR = {0};
    float prevT = 0.0f;
    for (int k = 0; k <= VC_TR_RING_SEGS; k++) {
        float frac = (float)k / (float)VC_TR_RING_SEGS;
        float th = frac * 2.0f * PI;
        float rr = radius;
        if (jitter > 0.0005f) {
            rr += jitter * sinf(th * 7.0f + phase) * sinf(th * 3.0f - phase * 1.7f);
        }
        Vector3 radial = Vector3Add(Vector3Scale(u, cosf(th)), Vector3Scale(v, sinf(th)));
        Vector3 tangent = Vector3Add(Vector3Scale(u, -sinf(th)), Vector3Scale(v, cosf(th)));
        Vector3 p = Vector3Add(center, Vector3Scale(radial, rr));
        Vector3 toCam = Vector3Subtract(cam.position, p);
        Vector3 side = Vector3CrossProduct(tangent, toCam);
        side = (Vector3LengthSqr(side) > 1e-6f) ? Vector3Normalize(side) : radial;

        Vector3 pL = Vector3Add(p, Vector3Scale(side, -halfW));
        Vector3 pR = Vector3Add(p, Vector3Scale(side,  halfW));
        if (k > 0) {
            rlCheckRenderBatchLimit(4);
            rlColor4ub(jByte, seedByte, 0, alphaByte);
            rlTexCoord2f(prevT, 0.0f); rlVertex3f(prevL.x, prevL.y, prevL.z);
            rlTexCoord2f(frac,  0.0f); rlVertex3f(pL.x, pL.y, pL.z);
            rlTexCoord2f(frac,  1.0f); rlVertex3f(pR.x, pR.y, pR.z);
            rlTexCoord2f(prevT, 1.0f); rlVertex3f(prevR.x, prevR.y, prevR.z);
        }
        prevL = pL; prevR = pR; prevT = frac;
    }
}

static void TR_EmitPolylineRibbon(const Vector3 *pts, int count, float halfW, bool isSpiral,
                                  unsigned char seedByte, unsigned char alphaByte, Camera3D cam)
{
    if (count < 2 || alphaByte == 0) return;
    unsigned char sByte = isSpiral ? 255 : 0;
    Vector3 prevL = {0}, prevR = {0};
    float prevU = 0.0f;
    for (int i = 0; i < count; i++) {
        float u = (float)i / (float)(count - 1);
        Vector3 p = pts[i];
        Vector3 q = (i > 0) ? pts[i - 1] : p;
        Vector3 r = (i < count - 1) ? pts[i + 1] : p;
        Vector3 tan = TR_SafeNorm(Vector3Subtract(r, q), (Vector3){ 0.0f, 1.0f, 0.0f });
        Vector3 toCam = Vector3Subtract(cam.position, p);
        Vector3 side = Vector3CrossProduct(tan, toCam);
        side = (Vector3LengthSqr(side) > 1e-6f) ? Vector3Normalize(side) : (Vector3){ 1.0f, 0.0f, 0.0f };
        float w = halfW * (isSpiral ? (1.0f - u * 0.80f) : 1.0f);
        Vector3 pL = Vector3Add(p, Vector3Scale(side, -w));
        Vector3 pR = Vector3Add(p, Vector3Scale(side,  w));
        if (i > 0) {
            rlCheckRenderBatchLimit(4);
            rlColor4ub(sByte, seedByte, 0, alphaByte);
            rlTexCoord2f(prevU, 0.0f); rlVertex3f(prevL.x, prevL.y, prevL.z);
            rlTexCoord2f(u,     0.0f); rlVertex3f(pL.x, pL.y, pL.z);
            rlTexCoord2f(u,     1.0f); rlVertex3f(pR.x, pR.y, pR.z);
            rlTexCoord2f(prevU, 1.0f); rlVertex3f(prevR.x, prevR.y, prevR.z);
        }
        prevL = pL; prevR = pR; prevU = u;
    }
}

static void TR_EmitSparkQuad(Vector3 head, Vector3 vel, float halfW, unsigned char alphaByte, Camera3D cam)
{
    if (alphaByte == 0) return;
    Vector3 tail = Vector3Subtract(head, Vector3Scale(vel, 0.055f));
    Vector3 dir = Vector3Subtract(head, tail);
    if (Vector3LengthSqr(dir) < 1e-5f) {
        tail = Vector3Subtract(head, (Vector3){ 0.0f, 0.08f, 0.0f });
        dir = (Vector3){ 0.0f, 0.08f, 0.0f };
    }
    Vector3 toCam = Vector3Subtract(cam.position, head);
    Vector3 side = Vector3CrossProduct(dir, toCam);
    side = (Vector3LengthSqr(side) > 1e-6f) ? Vector3Normalize(side) : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 hL = Vector3Add(head, Vector3Scale(side, -halfW));
    Vector3 hR = Vector3Add(head, Vector3Scale(side,  halfW));
    Vector3 tL = Vector3Add(tail, Vector3Scale(side, -halfW * 0.45f));
    Vector3 tR = Vector3Add(tail, Vector3Scale(side,  halfW * 0.45f));
    rlCheckRenderBatchLimit(4);
    rlColor4ub(255, 255, 255, alphaByte);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(hL.x, hL.y, hL.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(tL.x, tL.y, tL.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(tR.x, tR.y, tR.z);
    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(hR.x, hR.y, hR.z);
}

static void TR_DrawState(const VFX_TenRingsConfig *cfg, const VC_TR_RingState rings[VC_TR_RING_COUNT],
                         Vector3 origin, Vector3 forward, float t01, float age, float alphaMul,
                         const VC_TR_Spark *sparks, int sparkCount, unsigned int arcSeed, Camera3D cam)
{
    TR_InitShader();
    if (s_trShader.shader.id == 0 || alphaMul <= 0.004f) return;

    const VC_TR_Palette *pal = &k_trPalettes[TR_ValidPreset(cfg->preset)];
    VFX_TenRingsMode mode = TR_ValidMode(cfg->mode);
    float intensity = Clamp(isfinite(cfg->intensity) ? cfg->intensity : 1.15f, 0.2f, 3.0f);
    float bloom = Clamp(isfinite(cfg->bloomBoost) ? cfg->bloomBoost : 1.15f, 0.1f, 3.0f);
    float phaseV[4] = { t01, age, intensity, bloom };
    float sc = Clamp(isfinite(cfg->radiusScale) ? cfg->radiusScale : 1.0f, 0.4f, 3.0f);

    /* Aegis: the shield face is a single standing holy rune circle; rings are drawn after, behind it. */
    if (mode == VFX_TEN_RINGS_MODE_AEGIS) {
        Vector3 fwdA = TR_FlatForward(forward);
        Vector3 wc = Vector3Add((Vector3){ origin.x, origin.y + 1.06f, origin.z }, Vector3Scale(fwdA, 0.92f));
        VFX_ComposeRuneCircleVariant(wc, fwdA, VFX_RuneCircle_VariantForMaterial(VC_MAT_HOLY),
                                     0.95f * sc, Clamp(t01, 0.02f, 0.98f), 3);
    }

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDrawRenderBatchActive();
    SkillManager_BeginShader(s_trShader.shader);
    if (s_trShader.phase >= 0) SetShaderValue(s_trShader.shader, s_trShader.phase, phaseV, SHADER_UNIFORM_VEC4);
    if (s_trShader.body >= 0)  SetShaderValue(s_trShader.shader, s_trShader.body,  &pal->body, SHADER_UNIFORM_VEC3);
    if (s_trShader.mid >= 0)   SetShaderValue(s_trShader.shader, s_trShader.mid,   &pal->mid, SHADER_UNIFORM_VEC3);
    if (s_trShader.core >= 0)  SetShaderValue(s_trShader.shader, s_trShader.core,  &pal->core, SHADER_UNIFORM_VEC3);
    rlSetTexture(0);

    /* Pass 0: Primary forged+glowing rings + outer harmonic jitter filament rings */
    int pass0 = 0;
    if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass0, SHADER_UNIFORM_INT);
    rlBegin(RL_QUADS);
    rlNormal3f(0.0f, 1.0f, 0.0f);
    for (int i = 0; i < VC_TR_RING_COUNT; i++) {
        const VC_TR_RingState *rs = &rings[i];
        float a = Clamp(rs->alpha * alphaMul, 0.0f, 1.0f);
        if (a <= 0.01f) continue;
        unsigned char aByte  = (unsigned char)(a * 255.0f + 0.5f);
        unsigned char aJit   = (unsigned char)(Clamp(a * 0.78f, 0.0f, 1.0f) * 255.0f + 0.5f);
        unsigned char seedB  = (unsigned char)((i * 25) & 255);
        TR_EmitRingBand(rs->center, rs->normal, rs->radius, rs->halfW,
                        0.0f, age * 14.0f + (float)i * 2.1f, 0.0f, seedB, aByte, cam);
        TR_EmitRingBand(rs->center, rs->normal, rs->radius * 1.10f, rs->halfW * 0.42f,
                        rs->jitter, age * 17.0f + (float)i * 3.0f, 1.0f, seedB, aJit, cam);
    }
    rlEnd();
    rlDrawRenderBatchActive();

    /* Pass 1: Jagged chain lightning arcs (WHIP) or twin inward spiral ribbons (GALE) */
    if (cfg->showArcs && (mode == VFX_TEN_RINGS_MODE_WHIP || mode == VFX_TEN_RINGS_MODE_GALE)) {
        int pass1 = 1;
        if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass1, SHADER_UNIFORM_INT);
        unsigned int tick = arcSeed + (unsigned int)(age * 22.0f) * 73u;
        rlBegin(RL_QUADS);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        if (mode == VFX_TEN_RINGS_MODE_WHIP) {
            /* ONE continuous dragon-whip cord threading straight through all 10 rings */
            Vector3 cordPts[40];
            int cordCount = 0;
            Vector3 handAnchor = Vector3Subtract(rings[0].center, Vector3Scale(rings[0].normal, 0.32f * sc));
            cordPts[cordCount++] = handAnchor;
            for (int i = 0; i < VC_TR_RING_COUNT && cordCount < 40; i++) {
                if (i > 0) {
                    Vector3 mid = Vector3Lerp(rings[i - 1].center, rings[i].center, 0.5f);
                    if (cordCount < 39) cordPts[cordCount++] = mid;
                }
                cordPts[cordCount++] = rings[i].center;
            }
            float cordAlpha = Clamp(rings[0].alpha * alphaMul * 0.96f, 0.0f, 1.0f);
            if (cordAlpha > 0.02f) {
                unsigned char ca = (unsigned char)(cordAlpha * 255.0f + 0.5f);
                TR_EmitPolylineRibbon(cordPts, cordCount, 0.042f * sc, true, 12, ca, cam);
                /* Secondary crackling energy filament winding gently around the single cord */
                Vector3 crackPts[40];
                for (int m = 0; m < cordCount; m++) {
                    float u = (float)m / (float)(cordCount - 1);
                    float env = sinf(u * PI);
                    float jx = TR_HashSigned(tick + (unsigned int)(m * 23 + 5)) * 0.07f * sc * env;
                    float jy = TR_HashSigned(tick + (unsigned int)(m * 41 + 9)) * 0.06f * sc * env;
                    float jz = TR_HashSigned(tick + (unsigned int)(m * 67 + 13)) * 0.07f * sc * env;
                    crackPts[m] = (Vector3){ cordPts[m].x + jx, cordPts[m].y + jy, cordPts[m].z + jz };
                }
                unsigned char fa = (unsigned char)(Clamp(cordAlpha * 0.72f, 0.0f, 1.0f) * 255.0f + 0.5f);
                TR_EmitPolylineRibbon(crackPts, cordCount, 0.020f * sc, false, 88, fa, cam);
            }
        } else {
            /* GALE twin inward spiral ribbons */
            Vector3 chest = { origin.x, origin.y + 1.06f, origin.z };
            Vector3 pts[24];
            unsigned char aSp = (unsigned char)(Clamp(alphaMul * 0.72f, 0.0f, 1.0f) * 255.0f + 0.5f);
            for (int d = 0; d < 2; d++) {
                float baseAng = (float)d * PI;
                for (int m = 0; m < 24; m++) {
                    float u = (float)m / 23.0f;
                    float ang = age * 3.4f + baseAng - (float)m * 0.22f;
                    float r = (1.12f - 0.52f * u) * sc;
                    pts[m] = (Vector3){
                        chest.x + cosf(ang) * r,
                        chest.y + sinf(ang * 1.5f) * 0.34f * sc,
                        chest.z + sinf(ang) * r
                    };
                }
                TR_EmitPolylineRibbon(pts, 24, 0.068f * sc, true, (unsigned char)(d * 120), aSp, cam);
            }
        }
        rlEnd();
        rlDrawRenderBatchActive();
    }

    /* Pass 2: Velocity-stretched spark streaks */
    if (sparks && sparkCount > 0) {
        int pass2 = 2;
        if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass2, SHADER_UNIFORM_INT);
        rlBegin(RL_QUADS);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        for (int i = 0; i < sparkCount; i++) {
            float lFrac = Clamp(sparks[i].life / fmaxf(0.05f, sparks[i].maxLife), 0.0f, 1.0f);
            unsigned char sa = (unsigned char)(lFrac * alphaMul * 255.0f + 0.5f);
            TR_EmitSparkQuad(sparks[i].pos, sparks[i].vel, 0.022f * sc, sa, cam);
        }
        rlEnd();
        rlDrawRenderBatchActive();
    }

    SkillManager_EndShader();
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlDrawRenderBatchActive();
    VFXRender_EndDraw(&scope);
}

void VFX_ComposeTenRingsEx(Vector3 center, Vector3 forward, float t01,
                           const VFX_TenRingsConfig *cfgIn, Camera3D cam)
{
    VFX_TenRingsConfig cfg = cfgIn ? *cfgIn : VFX_TenRings_DefaultConfig(VFX_TEN_RINGS_MODE_WHIP, VFX_TEN_RINGS_HOLY);
    float dur = (isfinite(cfg.duration) && cfg.duration > 0.1f) ? cfg.duration : 1.5f;
    float clampedT = Clamp(t01, 0.0f, 1.0f);
    float age = clampedT * dur;

    VC_TR_RingState rings[VC_TR_RING_COUNT];
    TR_EvalRings(&cfg, center, forward, false, (Vector3){0}, (Vector3){0}, (Vector3){0}, (Vector3){0},
                 clampedT, age, rings);

    /* Deterministic preview sparks radiating off rings for headless matrix captures */
    VC_TR_Spark previewSparks[28];
    int pCount = 0;
    unsigned int seed = (unsigned int)(cfg.seed * 997.0f) + 1337u + (unsigned int)cfg.mode * 97u;
    for (int i = 0; i < 28; i++) {
        const VC_TR_RingState *rs = &rings[i % VC_TR_RING_COUNT];
        float a = (float)i * 2.39996f + age * 2.6f;
        float ph = fmodf(age * 1.45f + (float)i * 0.19f, 1.0f);
        Vector3 dir = { cosf(a), 0.35f + 0.5f * TR_HashSigned(seed + (unsigned int)i * 19u), sinf(a) };
        Vector3 p = Vector3Add(rs->center, Vector3Scale(dir, rs->radius + ph * 0.95f));
        previewSparks[pCount].pos = p;
        previewSparks[pCount].vel = Vector3Scale(dir, 2.2f);
        previewSparks[pCount].life = 1.0f - ph;
        previewSparks[pCount].maxLife = 1.0f;
        previewSparks[pCount].gravity = 0.0f;
        pCount++;
    }

    TR_DrawState(&cfg, rings, center, forward, clampedT, age, 1.0f, previewSparks, pCount, seed, cam);
}

static VC_TR_Inst *TR_Find(int handle)
{
    if (handle <= 0) return NULL;
    for (int i = 0; i < VC_TR_MAX_INST; i++) {
        if (s_trPool[i].active && s_trPool[i].id == handle) return &s_trPool[i];
    }
    return NULL;
}

int VFX_TenRings_SpawnEx(Vector3 origin, Vector3 forward, const VFX_TenRingsConfig *cfgIn)
{
    int slot = -1;
    for (int i = 0; i < VC_TR_MAX_INST; i++) {
        if (!s_trPool[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;

    VC_TR_Inst *inst = &s_trPool[slot];
    memset(inst, 0, sizeof(*inst));
    inst->active   = true;
    inst->id       = s_trNextId++;
    if (s_trNextId <= 0) s_trNextId = 1;
    inst->cfg      = cfgIn ? *cfgIn : VFX_TenRings_DefaultConfig(VFX_TEN_RINGS_MODE_FOREARM, VFX_TEN_RINGS_HOLY);
    inst->origin   = origin;
    inst->forward  = TR_FlatForward(forward);
    inst->duration = (isfinite(inst->cfg.duration) && inst->cfg.duration > 0.1f) ? inst->cfg.duration : 1.0f;
    inst->rng      = (unsigned int)(inst->id * 7919 + 104729);
    return inst->id;
}

void VFX_TenRings_SetTransform(int handle, Vector3 origin, Vector3 forward)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst) return;
    inst->origin = origin;
    inst->forward = TR_FlatForward(forward);
}

void VFX_TenRings_SetAnchors(int handle, Vector3 rightElbow, Vector3 rightHand,
                             Vector3 leftElbow, Vector3 leftHand)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst) return;
    inst->hasAnchors = true;
    inst->rElbow = rightElbow;
    inst->rHand  = rightHand;
    inst->lElbow = leftElbow;
    inst->lHand  = leftHand;
}

void VFX_TenRings_TriggerBurst(int handle, Vector3 pos, int sparkCount)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst) return;
    inst->burstFlash = 1.0f;
    inst->burstPos = pos;
    TR_BurstSparks(inst, pos, Clamp(sparkCount, 6, 36), 3.6f, 4.8f);
}

void VFX_TenRings_Stop(int handle)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (inst && !inst->stopping) {
        inst->stopping = true;
        inst->fadeTimer = 0.22f;
    }
}

void VFX_TenRings_Kill(int handle)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (inst) inst->active = false;
}

static void VC_TenRings_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < VC_TR_MAX_INST; i++) {
        VC_TR_Inst *inst = &s_trPool[i];
        if (!inst->active) continue;
        inst->elapsed += dt;
        if (inst->burstFlash > 0.0f) {
            inst->burstFlash = fmaxf(0.0f, inst->burstFlash - dt * 4.0f);
        }

        float t01 = inst->cfg.persistent ? fmodf(inst->elapsed, inst->duration) / inst->duration
                                         : Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f);
        VC_TR_RingState target[VC_TR_RING_COUNT];
        TR_EvalRings(&inst->cfg, inst->origin, inst->forward,
                     inst->hasAnchors, inst->rElbow, inst->rHand, inst->lElbow, inst->lHand,
                     t01, inst->elapsed, target);

        float blend = inst->cfg.persistent ? (1.0f - expf(-dt * 36.0f)) : (1.0f - expf(-dt * 20.0f));
        for (int k = 0; k < VC_TR_RING_COUNT; k++) {
            Vector3 oldPos = inst->ringsInit ? inst->rings[k].center : target[k].center;
            if (!inst->ringsInit) {
                inst->rings[k] = target[k];
            } else {
                inst->rings[k].center = Vector3Lerp(inst->rings[k].center, target[k].center, blend);
                inst->rings[k].normal = TR_SafeNorm(Vector3Lerp(inst->rings[k].normal, target[k].normal, blend), target[k].normal);
                inst->rings[k].radius = Lerp(inst->rings[k].radius, target[k].radius, blend);
                inst->rings[k].halfW  = Lerp(inst->rings[k].halfW, target[k].halfW, blend);
                inst->rings[k].alpha  = target[k].alpha;
                inst->rings[k].jitter = target[k].jitter;
            }
            Vector3 vel = Vector3Scale(Vector3Subtract(inst->rings[k].center, oldPos), 1.0f / fmaxf(dt, 0.001f));
            float speed = Vector3Length(vel);
            float sparkProb = inst->cfg.persistent
                ? ((speed > 1.8f) ? fminf(0.18f, (speed - 1.8f) * dt * 0.65f) : 0.0f)
                : fminf(0.35f, speed * dt * 1.4f);
            if (!inst->stopping && TR_Rand01(&inst->rng) < sparkProb) {
                float ang = TR_Rand01(&inst->rng) * 2.0f * PI;
                Vector3 u, v;
                VC_PlaneFrame(inst->rings[k].normal, &u, &v);
                Vector3 sp = Vector3Add(inst->rings[k].center,
                             Vector3Add(Vector3Scale(u, cosf(ang) * inst->rings[k].radius),
                                        Vector3Scale(v, sinf(ang) * inst->rings[k].radius)));
                Vector3 sv = {
                    vel.x * 0.25f + (TR_Rand01(&inst->rng) - 0.5f) * 1.2f,
                    vel.y * 0.25f + (TR_Rand01(&inst->rng) - 0.2f) * 1.2f,
                    vel.z * 0.25f + (TR_Rand01(&inst->rng) - 0.5f) * 1.2f
                };
                float g = (inst->cfg.mode == VFX_TEN_RINGS_MODE_GALE) ? -0.4f : 4.2f;
                TR_SpawnSpark(inst, sp, sv, 0.25f + 0.35f * TR_Rand01(&inst->rng), g);
            }
        }
        inst->ringsInit = true;

        /* Trigger signature one-shot bursts matching WebGL once() flags */
        if (inst->cfg.mode == VFX_TEN_RINGS_MODE_SLAM && !inst->slamBurstDone && t01 >= 0.50f) {
            inst->slamBurstDone = true;
            Vector3 imp = Vector3Add(inst->origin, Vector3Scale(inst->forward, 1.10f));
            imp.y = VFX_GroundHeightFromMap(imp.x, imp.z, NULL) + 0.14f;
            TR_BurstSparks(inst, imp, 32, 4.4f, 6.2f);
        }
        if (inst->cfg.mode == VFX_TEN_RINGS_MODE_SCATTER && !inst->scatterBurstDone && t01 >= 0.27f) {
            inst->scatterBurstDone = true;
            Vector3 ctr = { inst->origin.x, inst->origin.y + 1.06f, inst->origin.z };
            TR_BurstSparks(inst, ctr, 36, 5.0f, 3.8f);
        }

        /* Step sparks (centripetal attraction in Gale mode, gravity + drag otherwise) */
        Vector3 chest = { inst->origin.x, inst->origin.y + 1.06f, inst->origin.z };
        for (int s = inst->sparkCount - 1; s >= 0; s--) {
            VC_TR_Spark *sp = &inst->sparks[s];
            sp->life -= dt;
            if (sp->life <= 0.0f) {
                inst->sparks[s] = inst->sparks[--inst->sparkCount];
                continue;
            }
            if (inst->cfg.mode == VFX_TEN_RINGS_MODE_GALE) {
                sp->vel.x += (chest.x - sp->pos.x) * dt * 4.5f;
                sp->vel.y += (chest.y - sp->pos.y) * dt * 4.5f;
                sp->vel.z += (chest.z - sp->pos.z) * dt * 4.5f;
            }
            sp->vel.y -= sp->gravity * dt;
            float drag = fmaxf(0.0f, 1.0f - dt * 1.6f);
            sp->vel.x *= drag;
            sp->vel.z *= drag;
            sp->pos = Vector3Add(sp->pos, Vector3Scale(sp->vel, dt));
        }

        if (inst->stopping) {
            inst->fadeTimer -= dt;
            if (inst->fadeTimer <= 0.0f) inst->active = false;
        } else if (!inst->cfg.persistent && inst->elapsed >= inst->duration) {
            inst->stopping = true;
            inst->fadeTimer = 0.22f;
        }
    }
}

static void VC_TenRings_Draw3D(Camera3D cam)
{
    for (int i = 0; i < VC_TR_MAX_INST; i++) {
        const VC_TR_Inst *inst = &s_trPool[i];
        if (!inst->active || !inst->ringsInit) continue;
        float t01 = Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f);
        float fade = inst->stopping ? Clamp(inst->fadeTimer / 0.22f, 0.0f, 1.0f) : 1.0f;
        TR_DrawState(&inst->cfg, inst->rings, inst->origin, inst->forward,
                     t01, inst->elapsed, fade, inst->sparks, inst->sparkCount,
                     (unsigned int)inst->id * 97u, cam);
    }
}

#endif /* VC_METAL_TEN_RINGS_INL */
