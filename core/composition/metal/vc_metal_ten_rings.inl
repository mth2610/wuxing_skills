// vc_metal_ten_rings.inl — Thập Hoàn Vũ Điệu (Ten Luminous Metal Rings)
// Included once via metal/metal.inl -> visual_composer.c
//
// Ten solid bands shared by the worn pose, seven casts and the preview.

#ifndef VC_METAL_TEN_RINGS_INL
#define VC_METAL_TEN_RINGS_INL

#ifndef PI
#define PI 3.1415926535f
#endif

#include "vc_metal_ten_rings_motion.inl"
#define VC_TR_RING_SEGS     48
#define VC_TR_MAX_INST      12
#define VC_TR_MAX_SPARKS    72
#define VC_TR_MAX_PULSES    16
#define VC_TR_WAKE_FRAMES   22
#define VC_TR_WAKE_SEGS_MAX 20
#define VC_TR_MAX_WISPS     120
#define VC_TR_MAX_EMBERS    72
#define VC_TR_NOISE_RES     256

typedef struct {
    Vector3 body;   /* Dark forged carrier for bright-bg darken% */
    Vector3 mid;    /* Primary luminous aura color */
    Vector3 core;   /* Razor incandescent inner spine */
    VC_MaterialId mat;
} VC_TR_Palette;

static const VC_TR_Palette k_trPalettes[VFX_TEN_RINGS_PRESET_COUNT] = {
    [VFX_TEN_RINGS_HOLY] = {
        { 0.135f, 0.078f, 0.022f },   /* burnished bronze-amber carrier (matches VC_MAT_HOLY ink) */
        { 0.910f, 0.480f, 0.100f },   /* WebGL Shang-Chi edge #e87a1a */
        { 1.000f, 0.810f, 0.420f },   /* WebGL Shang-Chi core #ffcf6b */
        VC_MAT_HOLY
    },
    [VFX_TEN_RINGS_LAM_NGAN] = {
        { 0.032f, 0.062f, 0.145f },
        { 0.140f, 0.450f, 1.000f },   /* WebGL Wenwu edge #2374ff */
        { 0.620f, 0.910f, 1.000f },   /* WebGL Wenwu core #9ee8ff */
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
        { 1.000f, 0.420f, 0.075f },
        { 1.000f, 0.860f, 0.580f },   /* warm white-gold spine (WebGL core family) */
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
    int pass, phase, body, mid, core, surge;
} VC_TR_Shader;

typedef struct {
    Shader shader;
    int noiseTex;
    int pass, phase, mid, core, surge;
} VC_TR_QiShader;

static VC_TR_Shader   s_trShader = {0};
static bool           s_trShaderTried = false;
static VC_TR_QiShader s_trQiShader = {0};
static bool           s_trQiShaderTried = false;

static unsigned char  s_trNoisePixels[VC_TR_NOISE_RES * VC_TR_NOISE_RES * 4];
static float          s_trNoiseCurlTmp[VC_TR_NOISE_RES * VC_TR_NOISE_RES];
static Texture2D      s_trNoiseTex = {0};
static bool           s_trNoiseReady = false;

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
    Vector3 pos;
    Vector3 u;
    Vector3 v;
    Vector3 axis;
    float   radius;
    float   speed;
    float   arcLen;
    float   heat;
} VC_TR_WakeFrame;

typedef struct {
    Vector3 pos;
    Vector3 vel;
    float   age;
    float   maxLife;
    float   size0;
    float   rot;
    float   rotSpeed;
    float   seed;
    bool    active;
} VC_TR_Wisp;

typedef struct {
    Vector3 pos;
    Vector3 vel;
    float   age;
    float   maxLife;
    float   size;
    float   seed;
    bool    active;
} VC_TR_Ember;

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
    VC_TR_Shot shots[VC_TR_SHOTS];
    float   surge;     /* WebGL Tu Luc: 1 on trigger, linear decay 0.72/s */
    unsigned int rng;
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    Vector3         ringVel[VC_TR_RING_COUNT];
    Vector3         ringU[VC_TR_RING_COUNT];
    Vector3         ringV[VC_TR_RING_COUNT];
    float           ringArcLen[VC_TR_RING_COUNT];
    float           ringSpeed[VC_TR_RING_COUNT];
    VC_TR_WakeFrame wakeHist[VC_TR_RING_COUNT][VC_TR_WAKE_FRAMES];
    float           wakeAccum;
    bool            wakeInit;
    bool            ringsInit;
    float   deflectTimer;
    Vector3 deflectPos;
    bool    resonance;
    VC_TR_Spark sparks[VC_TR_MAX_SPARKS];
    int         sparkCount;
    VC_TR_Wisp  wisps[VC_TR_MAX_WISPS];
    VC_TR_Ember embers[VC_TR_MAX_EMBERS];
    bool        particlesSeeded;
} VC_TR_Inst;

static VC_TR_Inst s_trPool[VC_TR_MAX_INST];
static int        s_trNextId = 1;

typedef struct {
    bool               active;
    Vector3            center;
    Vector3            normal;
    VFX_TenRingsPreset preset;
    float              radius;
    float              elapsed;
    float              duration;
    float              intensity;
    bool               inward;
} VC_TR_Pulse;

static VC_TR_Pulse s_trPulses[VC_TR_MAX_PULSES];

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
        .core   = GetShaderLocation(sh, "u_core"),
        .surge  = GetShaderLocation(sh, "u_surge")
    };
}

static bool TR_InitQiShader(void)
{
    if (s_trQiShaderTried) return s_trQiShader.shader.id != 0;
    s_trQiShaderTried = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/ten_rings_qi.vs",
                                           "core/shaders/ten_rings_qi.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    int locPass = GetShaderLocation(sh, "u_pass");
    if (locPass < 0) return false;
    s_trQiShader = (VC_TR_QiShader){
        .shader   = sh,
        .noiseTex = GetShaderLocation(sh, "texture0"),
        .pass     = locPass,
        .phase    = GetShaderLocation(sh, "u_phase"),
        .mid      = GetShaderLocation(sh, "u_mid"),
        .core     = GetShaderLocation(sh, "u_core"),
        .surge    = GetShaderLocation(sh, "u_surge")
    };
    return true;
}

/* Exact CPU port of WebGL2 noiseBakeFS:
 * 256x256 seamless RGBA8 atlas (R: 5-oct FBM 6x6, G: silk wisps 4x12+8x22, BA: 2D curl). */
static inline float TR_Hash21(float x, float y)
{
    float px = x * 123.34f - floorf(x * 123.34f);
    float py = y * 456.21f - floorf(y * 456.21f);
    float d = px * (px + 45.32f) + py * (py + 45.32f);
    px += d;
    py += d;
    float p = px * py;
    return p - floorf(p);
}

static float TR_TileNoise2D(float u, float v, int perX, int perY)
{
    float px = u * (float)perX;
    float py = v * (float)perY;
    int ix = (int)floorf(px);
    int iy = (int)floorf(py);
    float fx = px - (float)ix;
    float fy = py - (float)iy;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);

    int x0 = ((ix % perX) + perX) % perX;
    int y0 = ((iy % perY) + perY) % perY;
    int x1 = (x0 + 1) % perX;
    int y1 = (y0 + 1) % perY;

    float n00 = TR_Hash21((float)x0, (float)y0);
    float n10 = TR_Hash21((float)x1, (float)y0);
    float n01 = TR_Hash21((float)x0, (float)y1);
    float n11 = TR_Hash21((float)x1, (float)y1);
    float nx0 = n00 + (n10 - n00) * ux;
    float nx1 = n01 + (n11 - n01) * ux;
    return nx0 + (nx1 - nx0) * uy;
}

static float TR_TileFbm2D(float u, float v, int baseX, int baseY)
{
    float sum = 0.0f;
    float amp = 0.5f;
    int px = baseX, py = baseY;
    for (int i = 0; i < 5; i++) {
        sum += amp * TR_TileNoise2D(u, v, px, py);
        px *= 2;
        py *= 2;
        amp *= 0.5f;
    }
    return sum;
}

static Texture2D TR_EnsureQiNoiseAtlas(void)
{
    if (s_trNoiseReady) return s_trNoiseTex;
    s_trNoiseReady = true;
    const int N = VC_TR_NOISE_RES;
    const float invN = 1.0f / (float)N;

    for (int y = 0; y < N; y++) {
        float v = ((float)y + 0.5f) * invN;
        for (int x = 0; x < N; x++) {
            float u = ((float)x + 0.5f) * invN;
            float fbm = TR_TileFbm2D(u, v, 6, 6);
            float w1  = TR_TileFbm2D(u + 0.17f, v + 0.31f, 4, 12);
            float w2  = TR_TileFbm2D(u + 0.63f, v + 0.11f, 8, 22);
            float wisps = Clamp(w1 * 0.60f + w2 * 0.40f, 0.0f, 1.0f);
            s_trNoiseCurlTmp[y * N + x] = TR_TileFbm2D(u, v, 4, 4);

            int dst = (y * N + x) * 4;
            s_trNoisePixels[dst + 0] = (unsigned char)(Clamp(fbm,   0.0f, 1.0f) * 255.0f + 0.5f);
            s_trNoisePixels[dst + 1] = (unsigned char)(wisps * 255.0f + 0.5f);
        }
    }
    for (int y = 0; y < N; y++) {
        int yD = (y + N - 1) & (N - 1);
        int yU = (y + 1) & (N - 1);
        for (int x = 0; x < N; x++) {
            int xL = (x + N - 1) & (N - 1);
            int xR = (x + 1) & (N - 1);
            float pL = s_trNoiseCurlTmp[y * N + xL];
            float pR = s_trNoiseCurlTmp[y * N + xR];
            float pD = s_trNoiseCurlTmp[yD * N + x];
            float pU = s_trNoiseCurlTmp[yU * N + x];
            /* Match WebGL2 curl scaling across 256->512 texel step (14.0 vs 28.0) */
            float cx = Clamp(((pU - pD) * 14.0f) * 0.5f + 0.5f, 0.0f, 1.0f);
            float cy = Clamp((-(pR - pL) * 14.0f) * 0.5f + 0.5f, 0.0f, 1.0f);
            int dst = (y * N + x) * 4;
            s_trNoisePixels[dst + 2] = (unsigned char)(cx * 255.0f + 0.5f);
            s_trNoisePixels[dst + 3] = (unsigned char)(cy * 255.0f + 0.5f);
        }
    }

    Image img = {
        .data    = s_trNoisePixels,
        .width   = N,
        .height  = N,
        .mipmaps = 1,
        .format  = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
    };
    s_trNoiseTex = LoadTextureFromImage(img);
    if (s_trNoiseTex.id != 0) {
        SetTextureFilter(s_trNoiseTex, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_trNoiseTex, TEXTURE_WRAP_REPEAT);
    }
    return s_trNoiseTex;
}

static void TR_ParallelTransportFrame(Vector3 *u, Vector3 *v, Vector3 axis)
{
    float d = Vector3DotProduct(*u, axis);
    Vector3 proj = Vector3Subtract(*u, Vector3Scale(axis, d));
    if (Vector3LengthSqr(proj) > 1e-6f) {
        *u = Vector3Normalize(proj);
    } else {
        Vector3 ref = (fabsf(axis.y) < 0.9f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
        *u = TR_SafeNorm(Vector3CrossProduct(ref, axis), (Vector3){ 1.0f, 0.0f, 0.0f });
    }
    *v = TR_SafeNorm(Vector3CrossProduct(axis, *u), (Vector3){ 0.0f, 0.0f, 1.0f });
}

static void TR_ResolveQiBudgets(int *outFrames, int *outSegs, int *outWisps, int *outEmbers)
{
    GfxQuality tier = GfxQuality_Get();
    if (tier <= GFX_LOW) {
        *outFrames = 10; *outSegs = 12; *outWisps = 40;  *outEmbers = 24;
    } else if (tier == GFX_MED) {
        *outFrames = 16; *outSegs = 16; *outWisps = 80;  *outEmbers = 48;
    } else {
        *outFrames = VC_TR_WAKE_FRAMES; *outSegs = VC_TR_WAKE_SEGS_MAX;
        *outWisps = VC_TR_MAX_WISPS;    *outEmbers = VC_TR_MAX_EMBERS;
    }
}

static VFX_TenRingsPreset TR_ValidPreset(VFX_TenRingsPreset p)
{
    return ((unsigned int)p < VFX_TEN_RINGS_PRESET_COUNT) ? p : VFX_TEN_RINGS_HOLY;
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
        .mode          = TR_ValidMode(mode),
        .preset        = TR_ValidPreset(preset),
        .radiusScale   = 1.0f,
        .range         = 5.2f,
        .duration      = 1.25f,
        .intensity     = preset == VFX_TEN_RINGS_HAN_THIET ? 1.0f : 1.15f,
        .bloomBoost    = preset == VFX_TEN_RINGS_HAN_THIET ? 0.50f : 1.15f,
        .showArcs      = true,
        .seed          = 0.0f,
        .auraIntensity = 1.0f,
        .auraReach     = 1.0f
    };
}

VFX_TenRingsConfig *VFX_TenRings_GetLiveConfig(void)
{
    if (!s_trLiveInit) {
        s_trLiveCfg = VFX_TenRings_DefaultConfig(VFX_TEN_RINGS_MODE_WHIP, VFX_TEN_RINGS_HAN_THIET);
        s_trLiveCfg.range = 5.40f;
        s_trLiveCfg.duration = 1.45f;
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
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Qi Intensity", .group = "Ten Rings", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->auraIntensity, .minFloat = 0.0f, .maxFloat = 2.0f, .stepFloat = 0.05f
    };
    if (n < maxCount) out[n++] = (VFX_ParamDef){
        .name = "Wake Length", .group = "Ten Rings", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->auraReach, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.05f
    };
    return n;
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
        TR_SpawnSpark(inst, pos, v, 0.095f + 0.16f * TR_Rand01(&inst->rng), gravity);
    }
}

/* WebGL2 spawnWispOnRim: volumetric perimeter smoke/silk wisp born on the outer
 * rim, inheriting 35% ring velocity + radial/tangential burst + buoyant rise. */
static void TR_SpawnWispOnRing(VC_TR_Wisp *w, const VC_TR_RingState *ring,
                               Vector3 ringU, Vector3 ringV, Vector3 ringAxis,
                               Vector3 ringVel, unsigned int *rng, bool burst)
{
    float ang = TR_Rand01(rng) * 2.0f * PI;
    float ca = cosf(ang), sa = sinf(ang);
    float rad = fmaxf(ring->radius, 0.06f);
    float rOff = rad * (1.08f + (TR_Rand01(rng) - 0.5f) * 0.06f);
    float yOff = (TR_Rand01(rng) - 0.5f) * (rad * 0.12f);

    Vector3 rx = Vector3Add(Vector3Scale(ringU, ca), Vector3Scale(ringV, sa));
    Vector3 tx = Vector3Add(Vector3Scale(ringU, -sa), Vector3Scale(ringV, ca));

    w->pos = Vector3Add(ring->center,
             Vector3Add(Vector3Scale(rx, rOff), Vector3Scale(ringAxis, yOff)));

    float radBoost = (burst ? (1.40f + 1.20f * TR_Rand01(rng)) : (0.14f + 0.16f * TR_Rand01(rng))) * rad;
    float tanBoost = 0.25f * rad;
    float lift     = (0.20f + 0.16f * TR_Rand01(rng)) * rad;
    w->vel = (Vector3){
        ringVel.x * 0.35f + rx.x * radBoost + tx.x * tanBoost,
        ringVel.y * 0.35f + rx.y * radBoost + tx.y * tanBoost + lift,
        ringVel.z * 0.35f + rx.z * radBoost + tx.z * tanBoost
    };

    w->age      = 0.0f;
    w->maxLife  = burst ? (0.55f + 0.45f * TR_Rand01(rng)) : (0.75f + 0.70f * TR_Rand01(rng));
    w->size0    = (burst ? (0.62f + 0.34f * TR_Rand01(rng)) : (0.52f + 0.32f * TR_Rand01(rng))) * rad;
    w->rot      = TR_Rand01(rng) * 2.0f * PI;
    w->rotSpeed = (TR_Rand01(rng) - 0.5f) * 1.6f;
    w->seed     = TR_Rand01(rng);
    w->active   = true;
}

/* WebGL2 spawnEmberOnRim: crisp twinkling micro-ember born on the outer rim. */
static void TR_SpawnEmberOnRing(VC_TR_Ember *e, const VC_TR_RingState *ring,
                                Vector3 ringU, Vector3 ringV,
                                Vector3 ringVel, unsigned int *rng, bool burst)
{
    float ang = TR_Rand01(rng) * 2.0f * PI;
    float ca = cosf(ang), sa = sinf(ang);
    float rad = fmaxf(ring->radius, 0.06f);
    float rOff = rad * 1.085f;

    Vector3 rx = Vector3Add(Vector3Scale(ringU, ca), Vector3Scale(ringV, sa));
    Vector3 tx = Vector3Add(Vector3Scale(ringU, -sa), Vector3Scale(ringV, ca));

    e->pos = Vector3Add(ring->center, Vector3Scale(rx, rOff));

    float radBoost = (burst ? (2.20f + 1.80f * TR_Rand01(rng)) : (0.22f + 0.32f * TR_Rand01(rng))) * rad;
    float tanBoost = 0.55f * rad;
    float jitter   = 0.22f * rad;
    e->vel = (Vector3){
        ringVel.x * 0.40f + rx.x * radBoost + tx.x * tanBoost + (TR_Rand01(rng) - 0.5f) * jitter,
        ringVel.y * 0.40f + rx.y * radBoost + tx.y * tanBoost + (0.24f + 0.20f * TR_Rand01(rng)) * rad,
        ringVel.z * 0.40f + rx.z * radBoost + tx.z * tanBoost + (TR_Rand01(rng) - 0.5f) * jitter
    };

    e->age     = 0.0f;
    e->maxLife = burst ? (0.48f + 0.45f * TR_Rand01(rng)) : (0.60f + 0.70f * TR_Rand01(rng));
    e->size    = (0.14f + 0.12f * TR_Rand01(rng)) * rad;
    e->seed    = TR_Rand01(rng);
    e->active  = true;
}

/* Closed chamfered section in (radial, axial) half-widths. Emit only the
 * visible faces, from the bore to the outer wall: the VFX pass shares scene
 * depth and must not write it. R selects the finish, G carries world up. */
static void TR_EmitRingBand(const VC_TR_RingState *ring, unsigned char alpha, Camera3D cam)
{
    static const struct {
        float r, h, nr, nh;
        unsigned char finish;
    } section[] = {
        { -0.52f,  0.80f, -1.0f,  0.0f, 255 },  /* bore */
        { -0.52f, -0.80f, -0.7071f, -0.7071f, 85 },
        { -0.32f, -1.00f,  0.0f, -1.0f, 170 },  /* end face */
        {  0.32f, -1.00f,  0.7071f, -0.7071f, 85 },
        {  0.52f, -0.80f,  1.0f,  0.0f, 0 },    /* outer wall */
        {  0.52f,  0.80f,  0.7071f,  0.7071f, 85 },
        {  0.32f,  1.00f,  0.0f,  1.0f, 170 },
        { -0.32f,  1.00f, -0.7071f,  0.7071f, 85 }
    };
    static const int order[] = { 0, 1, 7, 2, 6, 3, 5, 4 };
    if (ring->radius <= 0.01f || ring->halfW <= 0.002f || !alpha) return;
    Vector3 axis = TR_SafeNorm(ring->normal, (Vector3){ 0.0f, 1.0f, 0.0f });
    Vector3 u, v, radial[VC_TR_RING_SEGS];
    VC_PlaneFrame(axis, &u, &v);
    for (int k = 0; k < VC_TR_RING_SEGS; k++) {
        float a = (2.0f * PI / VC_TR_RING_SEGS) * (float)k + ring->spin;
        radial[k] = Vector3Add(Vector3Scale(u, cosf(a)), Vector3Scale(v, sinf(a)));
    }
    unsigned char heat = (unsigned char)(255.0f * Clamp(ring->heat, 0.0f, 1.0f) + 0.5f);
    Vector3 eye = Vector3Subtract(cam.position, ring->center);
    float axial = Vector3DotProduct(axis, eye);
    float chord = cosf(PI / VC_TR_RING_SEGS);
    for (int face = 0; face < 8; face++) {
        int i = order[face], j = (i + 1) % 8;
        float nr = section[i].nr, nh = section[i].nh;
        float r0 = ring->radius + ring->halfW * section[i].r;
        float r1 = ring->radius + ring->halfW * section[j].r;
        float h0 = ring->halfW * section[i].h;
        float h1 = ring->halfW * section[j].h;
        Vector3 p0 = Vector3Add(ring->center, Vector3Scale(axis, h0));
        Vector3 p1 = Vector3Add(ring->center, Vector3Scale(axis, h1));
        Vector3 tilt = Vector3Scale(axis, nh);
        float bias = chord * (nh * (axial - h0) - nr * r0);
        for (int k = 0; k < VC_TR_RING_SEGS; k++) {
            Vector3 a = radial[k], b = radial[(k + 1) % VC_TR_RING_SEGS];
            float side = Vector3DotProduct(Vector3Add(a, b), eye) * (0.5f / chord);
            if (nr * side + bias <= 0.0f) continue;
            rlCheckRenderBatchLimit(4);
            for (int q = 0; q < 4; q++) {
                int next = (q == 1 || q == 2);
                Vector3 ray = next ? b : a;
                Vector3 n = Vector3Add(tilt, Vector3Scale(ray, nr));
                Vector3 p = Vector3Add(q < 2 ? p0 : p1, Vector3Scale(ray, q < 2 ? r0 : r1));
                unsigned char sky = (unsigned char)(127.5f * (1.0f + Clamp(n.y, -1.0f, 1.0f)) + 0.5f);
                rlColor4ub(section[i].finish, sky, heat, alpha);
                rlNormal3f(n.x, n.y, n.z);
                rlTexCoord2f((float)(k + next) / VC_TR_RING_SEGS, q < 2 ? 0.0f : 1.0f);
                rlVertex3f(p.x, p.y, p.z);
            }
        }
    }
}

static void TR_EmitPolylineRibbon(const Vector3 *pts, int count, float halfW, const float *distance,
                                  unsigned char flagByte, unsigned char seedByte, unsigned char heat,
                                  unsigned char alphaByte, Camera3D cam)
{
    if (count < 2 || alphaByte == 0) return;
    Vector3 prevSide = {0};
    Vector3 prevL = {0}, prevR = {0};
    float prevU = 0.0f;
    for (int i = 0; i < count; i++) {
        float u = distance ? distance[i] : (float)i / (float)(count - 1);
        Vector3 p = pts[i];
        Vector3 q = (i > 0) ? pts[i - 1] : p;
        Vector3 r = (i < count - 1) ? pts[i + 1] : p;
        Vector3 tan = TR_SafeNorm(Vector3Subtract(r, q), (Vector3){ 0.0f, 1.0f, 0.0f });
        Vector3 toCam = Vector3Subtract(cam.position, p);
        Vector3 side = Vector3CrossProduct(tan, toCam);
        if (Vector3LengthSqr(side) < 1e-6f * Vector3LengthSqr(toCam)) {
            Vector3 ref = i > 0 ? prevSide : cam.up;
            side = Vector3Subtract(ref, Vector3Scale(tan, Vector3DotProduct(ref, tan)));
        }
        side = TR_SafeNorm(side, (Vector3){1,0,0});
        if (Vector3DotProduct(prevSide, side) < 0.0f) side = Vector3Scale(side, -1.0f);
        prevSide = side;
        float w = halfW * (distance ? 1.0f - u * 0.54f : 1.0f);
        Vector3 pL = Vector3Add(p, Vector3Scale(side, -w));
        Vector3 pR = Vector3Add(p, Vector3Scale(side,  w));
        if (i > 0) {
            rlCheckRenderBatchLimit(4);
            rlColor4ub(flagByte, seedByte, heat, alphaByte);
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

/* WebGL2 Layer A: Razor-thin engraving heat rim hugging ONLY the outer channel. */
static void TR_EmitHeatRim(const VC_TR_RingState *ring, unsigned char alphaByte)
{
    enum { RIM_SEGS = 28 };
    if (ring->radius <= 0.01f || ring->halfW <= 0.002f || alphaByte == 0) return;
    Vector3 axis = TR_SafeNorm(ring->normal, (Vector3){ 0.0f, 1.0f, 0.0f });
    Vector3 u, v;
    VC_PlaneFrame(axis, &u, &v);

    /* Inflated 1.03x-1.06x shell strictly outside the engraved outer steel wall */
    float rShell = ring->radius + ring->halfW * 0.52f + fmaxf(ring->radius * 0.032f, ring->halfW * 0.16f);
    float hHalf  = ring->halfW * 0.92f;
    Vector3 pBot = Vector3Subtract(ring->center, Vector3Scale(axis, hHalf));
    Vector3 pTop = Vector3Add(ring->center, Vector3Scale(axis, hHalf));
    unsigned char heatByte = (unsigned char)(255.0f * Clamp(ring->heat, 0.0f, 1.0f) + 0.5f);

    for (int k = 0; k < RIM_SEGS; k++) {
        float a0 = (2.0f * PI / RIM_SEGS) * (float)k + ring->spin;
        float a1 = (2.0f * PI / RIM_SEGS) * (float)(k + 1) + ring->spin;
        Vector3 d0 = Vector3Add(Vector3Scale(u, cosf(a0)), Vector3Scale(v, sinf(a0)));
        Vector3 d1 = Vector3Add(Vector3Scale(u, cosf(a1)), Vector3Scale(v, sinf(a1)));
        float u0 = (float)k / (float)RIM_SEGS;
        float u1 = (float)(k + 1) / (float)RIM_SEGS;

        Vector3 b0 = Vector3Add(pBot, Vector3Scale(d0, rShell));
        Vector3 b1 = Vector3Add(pBot, Vector3Scale(d1, rShell));
        Vector3 t1 = Vector3Add(pTop, Vector3Scale(d1, rShell));
        Vector3 t0 = Vector3Add(pTop, Vector3Scale(d0, rShell));

        rlCheckRenderBatchLimit(4);
        rlColor4ub(255, 255, heatByte, alphaByte);
        rlNormal3f(d0.x, d0.y, d0.z); rlTexCoord2f(u0, 0.0f); rlVertex3f(b0.x, b0.y, b0.z);
        rlNormal3f(d1.x, d1.y, d1.z); rlTexCoord2f(u1, 0.0f); rlVertex3f(b1.x, b1.y, b1.z);
        rlNormal3f(d1.x, d1.y, d1.z); rlTexCoord2f(u1, 1.0f); rlVertex3f(t1.x, t1.y, t1.z);
        rlNormal3f(d0.x, d0.y, d0.z); rlTexCoord2f(u0, 1.0f); rlVertex3f(t0.x, t0.y, t0.z);
    }
}

/* WebGL2 Layer B: Hollow swept ring-rim aerodynamic silk wake.
 * Sweeps the 360-degree outer rim across `frameCount` parallel-transported
 * historical transforms with age^1.8 organic curl and speed-gated visibility. */
static void TR_EmitHollowWake(const VC_TR_WakeFrame *hist, int frameCount, int rimSegs,
                              float simTime, float maxJumpDist, unsigned char alphaByte)
{
    if (!hist || frameCount < 2 || rimSegs < 6 || alphaByte == 0) return;
    if (rimSegs > VC_TR_WAKE_SEGS_MAX) rimSegs = VC_TR_WAKE_SEGS_MAX;

    float cosTbl[VC_TR_WAKE_SEGS_MAX + 1];
    float sinTbl[VC_TR_WAKE_SEGS_MAX + 1];
    for (int s = 0; s <= rimSegs; s++) {
        float ang = (2.0f * PI / (float)rimSegs) * (float)s;
        cosTbl[s] = cosf(ang);
        sinTbl[s] = sinf(ang);
    }

    Vector3 prevPos[VC_TR_WAKE_SEGS_MAX + 1];
    Vector3 prevNrm[VC_TR_WAKE_SEGS_MAX + 1];
    unsigned char prevAgeB = 0, prevSpdB = 0, prevHeatB = 0;
    float prevArc = 0.0f;
    bool prevValid = false;

    for (int f = 0; f < frameCount; f++) {
        const VC_TR_WakeFrame *h = &hist[f];
        float age = (float)f / (float)(frameCount - 1);
        float agePow = powf(age, 1.8f);
        float baseR = fmaxf(h->radius, 0.05f);
        /* Speed in ring-radii/sec -> smoothly vanishes when stationary/stopped */
        float speedR = h->speed / baseR;
        float speedMask = TR_Smooth01((speedR - 0.50f) / 3.0f);
        float rad = baseR * (1.03f + agePow * 0.26f);
        float curlAmp = agePow * (0.14f * baseR);
        float liftY = agePow * (0.10f * baseR);

        bool breakSeg = false;
        if (f > 0) {
            float jumpSq = Vector3DistanceSqr(h->pos, hist[f - 1].pos);
            if (jumpSq > maxJumpDist * maxJumpDist) breakSeg = true;
        }

        Vector3 curPos[VC_TR_WAKE_SEGS_MAX + 1];
        Vector3 curNrm[VC_TR_WAKE_SEGS_MAX + 1];
        for (int s = 0; s <= rimSegs; s++) {
            float thetaU = (float)s / (float)rimSegs;
            Vector3 radial = Vector3Add(Vector3Scale(h->u, cosTbl[s]), Vector3Scale(h->v, sinTbl[s]));
            float phase = thetaU * 12.56637f + h->arcLen * 1.4f - simTime * 2.2f;
            float cx = sinf(phase) * curlAmp;
            float cy = cosf(phase * 0.85f + 1.1f) * curlAmp + liftY;
            float cz = sinf(phase * 1.15f + 2.3f) * curlAmp;

            curPos[s] = (Vector3){
                h->pos.x + radial.x * rad + cx,
                h->pos.y + radial.y * rad + cy,
                h->pos.z + radial.z * rad + cz
            };
            curNrm[s] = radial;
        }

        unsigned char curAgeB  = (unsigned char)(age * 255.0f + 0.5f);
        unsigned char curSpdB  = (unsigned char)(speedMask * 255.0f + 0.5f);
        unsigned char curHeatB = (unsigned char)(Clamp(h->heat, 0.0f, 1.0f) * 255.0f + 0.5f);

        if (prevValid && !breakSeg && (prevSpdB > 0 || curSpdB > 0)) {
            for (int s = 0; s < rimSegs; s++) {
                float u0 = (float)s / (float)rimSegs;
                float u1 = (float)(s + 1) / (float)rimSegs;
                rlCheckRenderBatchLimit(4);
                rlColor4ub(prevAgeB, prevSpdB, prevHeatB, alphaByte);
                rlNormal3f(prevNrm[s].x, prevNrm[s].y, prevNrm[s].z);
                rlTexCoord2f(u0, prevArc);
                rlVertex3f(prevPos[s].x, prevPos[s].y, prevPos[s].z);

                rlNormal3f(prevNrm[s + 1].x, prevNrm[s + 1].y, prevNrm[s + 1].z);
                rlTexCoord2f(u1, prevArc);
                rlVertex3f(prevPos[s + 1].x, prevPos[s + 1].y, prevPos[s + 1].z);

                rlColor4ub(curAgeB, curSpdB, curHeatB, alphaByte);
                rlNormal3f(curNrm[s + 1].x, curNrm[s + 1].y, curNrm[s + 1].z);
                rlTexCoord2f(u1, h->arcLen);
                rlVertex3f(curPos[s + 1].x, curPos[s + 1].y, curPos[s + 1].z);

                rlNormal3f(curNrm[s].x, curNrm[s].y, curNrm[s].z);
                rlTexCoord2f(u0, h->arcLen);
                rlVertex3f(curPos[s].x, curPos[s].y, curPos[s].z);
            }
        }

        memcpy(prevPos, curPos, sizeof(Vector3) * (size_t)(rimSegs + 1));
        memcpy(prevNrm, curNrm, sizeof(Vector3) * (size_t)(rimSegs + 1));
        prevAgeB = curAgeB;
        prevSpdB = curSpdB;
        prevHeatB = curHeatB;
        prevArc = h->arcLen;
        prevValid = (h->radius > 0.01f);
    }
}

/* WebGL2 Layer C: Rotated Gaussian-masked domain-warped perimeter wisp billboard. */
static void TR_EmitWispQuad(const VC_TR_Wisp *w, Vector3 camR, Vector3 camU, float alphaMul)
{
    if (!w->active || w->age >= 1.0f || alphaMul <= 0.002f) return;
    float size = w->size0 * (1.0f + w->age * 1.35f);
    float halfS = size * 0.5f;
    float cs = cosf(w->rot), sn = sinf(w->rot);

    Vector3 axR = Vector3Add(Vector3Scale(camR, cs * halfS), Vector3Scale(camU, sn * halfS));
    Vector3 axU = Vector3Add(Vector3Scale(camR, -sn * halfS), Vector3Scale(camU, cs * halfS));

    Vector3 p0 = Vector3Subtract(Vector3Subtract(w->pos, axR), axU);
    Vector3 p1 = Vector3Subtract(Vector3Add(w->pos, axR), axU);
    Vector3 p2 = Vector3Add(Vector3Add(w->pos, axR), axU);
    Vector3 p3 = Vector3Add(Vector3Subtract(w->pos, axR), axU);

    unsigned char ageB  = (unsigned char)(Clamp(w->age, 0.0f, 1.0f) * 255.0f + 0.5f);
    unsigned char seedB = (unsigned char)(Clamp(w->seed, 0.0f, 1.0f) * 255.0f + 0.5f);
    unsigned char alpB  = (unsigned char)(Clamp(alphaMul, 0.0f, 1.0f) * 255.0f + 0.5f);

    rlCheckRenderBatchLimit(4);
    rlColor4ub(ageB, seedB, 255, alpB);
    rlNormal3f(0.0f, 1.0f, 0.0f);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(p0.x, p0.y, p0.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(p1.x, p1.y, p1.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(p2.x, p2.y, p2.z);
    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(p3.x, p3.y, p3.z);
}

/* WebGL2 Layer D: Crisp twinkling micro-ember billboard. */
static void TR_EmitEmberQuad(const VC_TR_Ember *e, Vector3 camR, Vector3 camU, float alphaMul)
{
    if (!e->active || e->age >= 1.0f || alphaMul <= 0.002f) return;
    float halfS = e->size * 0.5f;
    Vector3 axR = Vector3Scale(camR, halfS);
    Vector3 axU = Vector3Scale(camU, halfS);

    Vector3 p0 = Vector3Subtract(Vector3Subtract(e->pos, axR), axU);
    Vector3 p1 = Vector3Subtract(Vector3Add(e->pos, axR), axU);
    Vector3 p2 = Vector3Add(Vector3Add(e->pos, axR), axU);
    Vector3 p3 = Vector3Add(Vector3Subtract(e->pos, axR), axU);

    unsigned char ageB  = (unsigned char)(Clamp(e->age, 0.0f, 1.0f) * 255.0f + 0.5f);
    unsigned char seedB = (unsigned char)(Clamp(e->seed, 0.0f, 1.0f) * 255.0f + 0.5f);
    unsigned char alpB  = (unsigned char)(Clamp(alphaMul, 0.0f, 1.0f) * 255.0f + 0.5f);

    rlCheckRenderBatchLimit(4);
    rlColor4ub(ageB, seedB, 255, alpB);
    rlNormal3f(0.0f, 1.0f, 0.0f);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(p0.x, p0.y, p0.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(p1.x, p1.y, p1.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(p2.x, p2.y, p2.z);
    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(p3.x, p3.y, p3.z);
}

static void TR_DrawState(const VFX_TenRingsConfig *cfg, const VC_TR_RingState rings[VC_TR_RING_COUNT],
                         const VC_TR_WakeFrame wakeHist[VC_TR_RING_COUNT][VC_TR_WAKE_FRAMES],
                         int wakeFrameCount,
                         const VC_TR_Wisp *wisps, int wispCount,
                         const VC_TR_Ember *embers, int emberCount,
                         float t01, float age, float alphaMul, float surge,
                         const VC_TR_Spark *sparks, int sparkCount, Camera3D cam)
{
    TR_InitShader();
    if (s_trShader.shader.id == 0 || alphaMul <= 0.004f) return;

    const VC_TR_Palette *pal = &k_trPalettes[TR_ValidPreset(cfg->preset)];
    VFX_TenRingsMode mode = TR_ValidMode(cfg->mode);
    float intensity = Clamp(isfinite(cfg->intensity) ? cfg->intensity : 1.15f, 0.2f, 3.0f);
    float bloom = Clamp(isfinite(cfg->bloomBoost) ? cfg->bloomBoost : 1.15f, 0.1f, 3.0f);
    float phaseV[4] = { t01, age, intensity, bloom };
    float sc = Clamp(isfinite(cfg->radiusScale) ? cfg->radiusScale : 1.0f, 0.4f, 3.0f);
    bool legacyZeroQi = (cfg->auraIntensity == 0.0f && cfg->auraReach == 0.0f);
    float qiGain = legacyZeroQi ? 1.0f
        : Clamp(isfinite(cfg->auraIntensity) ? cfg->auraIntensity : 1.0f, 0.0f, 2.5f);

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
    float surgeV = Clamp(surge, 0.0f, 1.0f);
    if (s_trShader.surge >= 0) SetShaderValue(s_trShader.shader, s_trShader.surge, &surgeV, SHADER_UNIFORM_FLOAT);
    rlSetTexture(0);

    /* Pass 1: Draw taut tension filaments before the solid metal bands so the
     * rings cleanly occlude the strand wherever a forged wall crosses in front. */
    if (cfg->showArcs) {
        if (mode == VFX_TEN_RINGS_MODE_WHIP) {
            float envelope = TR_Smooth01((t01 - 0.08f) / 0.11f) * (1.0f - TR_Smooth01((t01 - 0.78f) / 0.13f));
            if (envelope > 0.01f) {
                int pass1 = 1;
                if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass1, SHADER_UNIFORM_INT);
                rlBegin(RL_QUADS);
                rlNormal3f(0.0f, 1.0f, 0.0f);
                Vector3 pts[VC_TR_RING_COUNT];
                for (int i = 0; i < VC_TR_RING_COUNT; ++i) pts[i] = rings[i].center;
                TR_EmitPolylineRibbon(pts, VC_TR_RING_COUNT, 0.032f * sc, NULL, 0, 90, 180,
                                      (unsigned char)(220.0f * alphaMul * envelope), cam);
                rlEnd();
                rlDrawRenderBatchActive();
            }
        } else if (mode == VFX_TEN_RINGS_MODE_AEGIS) {
            float envelope = TR_Smooth01((t01 - 0.14f) / 0.10f) * (1.0f - TR_Smooth01((t01 - 0.76f) / 0.12f));
            if (envelope > 0.01f) {
                static const int kIrisOrder[10] = { 0, 1, 2, 3, 5, 6, 7, 8, 9, 0 };
                int pass1 = 1;
                if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass1, SHADER_UNIFORM_INT);
                rlBegin(RL_QUADS);
                rlNormal3f(0.0f, 1.0f, 0.0f);
                Vector3 pts[10];
                for (int k = 0; k < 10; ++k) pts[k] = rings[kIrisOrder[k]].center;
                TR_EmitPolylineRibbon(pts, 10, 0.015f * sc, NULL, 255, 90, 128,
                                      (unsigned char)(115.0f * alphaMul * envelope), cam);
                rlEnd();
                rlDrawRenderBatchActive();
            }
        } else if (mode == VFX_TEN_RINGS_MODE_SCATTER) {
            float envelope = TR_Smooth01((t01 - 0.23f) / 0.08f) * (1.0f - TR_Smooth01((t01 - 0.50f) / 0.12f));
            if (envelope > 0.01f) {
                static const int kDecagonOrder[11] = { 0, 1, 2, 3, 4, 9, 8, 7, 6, 5, 0 };
                int pass1 = 1;
                if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass1, SHADER_UNIFORM_INT);
                rlBegin(RL_QUADS);
                rlNormal3f(0.0f, 1.0f, 0.0f);
                Vector3 pts[11];
                for (int k = 0; k < 11; ++k) pts[k] = rings[kDecagonOrder[k]].center;
                TR_EmitPolylineRibbon(pts, 11, 0.024f * sc, NULL, 255, 100, 220,
                                      (unsigned char)(195.0f * alphaMul * envelope), cam);
                rlEnd();
                rlDrawRenderBatchActive();
            }
        }
    }

    /* Pass 0: draw the ten solid bands far to near without changing scene depth. */
    int pass0 = 0;
    if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass0, SHADER_UNIFORM_INT);
    int order[VC_TR_RING_COUNT];
    float depth[VC_TR_RING_COUNT];
    Vector3 view = Vector3Subtract(cam.target, cam.position);
    for (int i = 0; i < VC_TR_RING_COUNT; i++) {
        depth[i] = Vector3DotProduct(Vector3Subtract(rings[i].center, cam.position), view);
        int j = i;
        while (j > 0 && depth[order[j - 1]] < depth[i]) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = i;
    }
    rlColor4ub(255, 255, 255, 255);
    rlBegin(RL_QUADS);
    for (int i = 0; i < VC_TR_RING_COUNT; i++) {
        const VC_TR_RingState *rs = &rings[order[i]];
        float a = Clamp(alphaMul, 0.0f, 1.0f);
        TR_EmitRingBand(rs, (unsigned char)(a * 255.0f + 0.5f), cam);
    }
    rlEnd();
    rlDrawRenderBatchActive();

    /* WebGL2 4-Layer Luminous Qi System (ten_rings_qi.vs/.fs):
     *   Layer A: Razor-thin engraving heat rim
     *   Layer B: Hollow swept ring-rim aerodynamic silk wake
     *   Layer C: Volumetric domain-warped perimeter wisps
     *   Layer D: Crisp twinkling micro-embers
     * Only 4 batched draw calls TOTAL for all 10 rings. */
    float effEnergy = intensity * qiGain * (1.0f + surgeV * 0.45f)
                    * (cfg->persistent ? 0.45f : 1.0f);
    bool leftMainShader = false;
    if (effEnergy > 0.01f && TR_InitQiShader()) {
        Texture2D noiseTex = TR_EnsureQiNoiseAtlas();
        if (s_trQiShader.shader.id != 0 && noiseTex.id != 0) {
            int maxFrames, rimSegs, maxWisps, maxEmbers;
            TR_ResolveQiBudgets(&maxFrames, &rimSegs, &maxWisps, &maxEmbers);

            leftMainShader = true;
            SkillManager_EndShader();
            rlDrawRenderBatchActive();
            BeginShaderMode(s_trQiShader.shader);

            float foldedT = fmodf(age, 120.0f);
            float qiPhase[4] = { t01, foldedT, effEnergy, bloom };
            if (s_trQiShader.noiseTex >= 0) SetShaderValueTexture(s_trQiShader.shader, s_trQiShader.noiseTex, noiseTex);
            if (s_trQiShader.phase >= 0)    SetShaderValue(s_trQiShader.shader, s_trQiShader.phase, qiPhase, SHADER_UNIFORM_VEC4);
            if (s_trQiShader.mid >= 0)      SetShaderValue(s_trQiShader.shader, s_trQiShader.mid,   &pal->mid, SHADER_UNIFORM_VEC3);
            if (s_trQiShader.core >= 0)     SetShaderValue(s_trQiShader.shader, s_trQiShader.core,  &pal->core, SHADER_UNIFORM_VEC3);
            if (s_trQiShader.surge >= 0)    SetShaderValue(s_trQiShader.shader, s_trQiShader.surge, &surgeV, SHADER_UNIFORM_FLOAT);

            unsigned char alphaB = (unsigned char)(Clamp(alphaMul, 0.0f, 1.0f) * 255.0f + 0.5f);

            /* Layer A: Engraving Heat Rim (1 batch) */
            {
                int passA = 0;
                if (s_trQiShader.pass >= 0) SetShaderValue(s_trQiShader.shader, s_trQiShader.pass, &passA, SHADER_UNIFORM_INT);
                rlSetTexture(noiseTex.id);
                rlBegin(RL_QUADS);
                for (int i = 0; i < VC_TR_RING_COUNT; i++) {
                    const VC_TR_RingState *rs = &rings[order[i]];
                    if (rs->heat + surgeV * 0.45f <= 0.08f) continue;
                    TR_EmitHeatRim(rs, alphaB);
                }
                rlEnd();
                rlDrawRenderBatchActive();
            }

            /* Layer B: Hollow Swept Ring-Rim Aerodynamic Wake (1 batch) */
            if (wakeHist && wakeFrameCount >= 2 && (!cfg->persistent || surgeV >= 0.05f)) {
                int useFrames = wakeFrameCount < maxFrames ? wakeFrameCount : maxFrames;
                int passB = 1;
                if (s_trQiShader.pass >= 0) SetShaderValue(s_trQiShader.shader, s_trQiShader.pass, &passB, SHADER_UNIFORM_INT);
                rlSetTexture(noiseTex.id);
                rlBegin(RL_QUADS);
                float maxJump = 1.95f * sc;
                for (int i = 0; i < VC_TR_RING_COUNT; i++) {
                    int rIdx = order[i];
                    if (rings[rIdx].heat + surgeV * 0.45f <= 0.12f) continue;
                    TR_EmitHollowWake(wakeHist[rIdx], useFrames, rimSegs, foldedT, maxJump, alphaB);
                }
                rlEnd();
                rlDrawRenderBatchActive();
            }

            Vector3 camR, camU, camF;
            VR_ComputeCameraBasis(cam, &camR, &camU, &camF);

            /* Layer C: Volumetric Domain-Warped Perimeter Wisps (1 batch) */
            if (wisps && wispCount > 0) {
                int nW = wispCount < maxWisps ? wispCount : maxWisps;
                int passC = 2;
                if (s_trQiShader.pass >= 0) SetShaderValue(s_trQiShader.shader, s_trQiShader.pass, &passC, SHADER_UNIFORM_INT);
                rlSetTexture(noiseTex.id);
                rlBegin(RL_QUADS);
                for (int i = 0; i < nW; i++) {
                    TR_EmitWispQuad(&wisps[i], camR, camU, alphaMul);
                }
                rlEnd();
                rlDrawRenderBatchActive();
            }

            /* Layer D: Crisp Twinkling Micro-Embers (1 batch) */
            if (embers && emberCount > 0) {
                int nE = emberCount < maxEmbers ? emberCount : maxEmbers;
                int passD = 3;
                if (s_trQiShader.pass >= 0) SetShaderValue(s_trQiShader.shader, s_trQiShader.pass, &passD, SHADER_UNIFORM_INT);
                rlSetTexture(noiseTex.id);
                rlBegin(RL_QUADS);
                for (int i = 0; i < nE; i++) {
                    TR_EmitEmberQuad(&embers[i], camR, camU, alphaMul);
                }
                rlEnd();
                rlDrawRenderBatchActive();
            }

            rlSetTexture(0);
            EndShaderMode();
            rlDrawRenderBatchActive();
        }
    }

    /* Pass 2: Velocity-stretched impact spark streaks (drawn on top) */
    if (sparks && sparkCount > 0) {
        if (leftMainShader) {
            SkillManager_BeginShader(s_trShader.shader);
            if (s_trShader.phase >= 0) SetShaderValue(s_trShader.shader, s_trShader.phase, phaseV, SHADER_UNIFORM_VEC4);
            if (s_trShader.body >= 0)  SetShaderValue(s_trShader.shader, s_trShader.body,  &pal->body, SHADER_UNIFORM_VEC3);
            if (s_trShader.mid >= 0)   SetShaderValue(s_trShader.shader, s_trShader.mid,   &pal->mid, SHADER_UNIFORM_VEC3);
            if (s_trShader.core >= 0)  SetShaderValue(s_trShader.shader, s_trShader.core,  &pal->core, SHADER_UNIFORM_VEC3);
            if (s_trShader.surge >= 0) SetShaderValue(s_trShader.shader, s_trShader.surge, &surgeV, SHADER_UNIFORM_FLOAT);
            rlSetTexture(0);
            leftMainShader = false;
        }
        int pass2 = 2;
        if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass2, SHADER_UNIFORM_INT);
        rlBegin(RL_QUADS);
        rlNormal3f(0.0f, 1.0f, 0.0f);
        for (int i = 0; i < sparkCount; i++) {
            float lFrac = Clamp(sparks[i].life / fmaxf(0.05f, sparks[i].maxLife), 0.0f, 1.0f);
            unsigned char sa = (unsigned char)(lFrac * alphaMul * 255.0f + 0.5f);
            TR_EmitSparkQuad(sparks[i].pos, sparks[i].vel, 0.013f * sc, sa, cam);
        }
        rlEnd();
        rlDrawRenderBatchActive();
    }

    if (!leftMainShader) {
        SkillManager_EndShader();
        rlDrawRenderBatchActive();
    }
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

    bool legacyZeroQi = (cfg.auraIntensity == 0.0f && cfg.auraReach == 0.0f);
    float wakeLenMult = legacyZeroQi ? 1.0f
        : Clamp(isfinite(cfg.auraReach) ? cfg.auraReach : 1.0f, 0.30f, 2.20f);
    float sampleDt = 0.010f * wakeLenMult;

    /* Synthesize exact WebGL2 backward ring-rim wake history with parallel transport. */
    static VC_TR_WakeFrame s_previewWake[VC_TR_RING_COUNT][VC_TR_WAKE_FRAMES];
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    VC_TR_RingState histStates[VC_TR_WAKE_FRAMES][VC_TR_RING_COUNT];

    for (int f = 0; f < VC_TR_WAKE_FRAMES; f++) {
        float ageF = fmaxf(0.0f, age - (float)f * sampleDt);
        float tF = Clamp(ageF / dur, 0.0f, 1.0f);
        TR_EvalRings(&cfg, center, forward, false, (Vector3){0}, (Vector3){0}, (Vector3){0}, (Vector3){0},
                     tF, ageF, NULL, histStates[f]);
    }
    memcpy(rings, histStates[0], sizeof(rings));

    for (int k = 0; k < VC_TR_RING_COUNT; k++) {
        Vector3 ax0 = TR_SafeNorm(histStates[0][k].normal, (Vector3){ 0.0f, 1.0f, 0.0f });
        Vector3 u, v;
        VC_PlaneFrame(ax0, &u, &v);

        /* Walk oldest -> newest for cumulative arcLen, newest -> oldest for parallel transport. */
        float arcAcc[VC_TR_WAKE_FRAMES];
        arcAcc[VC_TR_WAKE_FRAMES - 1] = 0.0f;
        for (int f = VC_TR_WAKE_FRAMES - 2; f >= 0; f--) {
            float d = Vector3Distance(histStates[f][k].center, histStates[f + 1][k].center);
            float rNorm = fmaxf(histStates[f][k].radius, 0.08f);
            arcAcc[f] = arcAcc[f + 1] + d / rNorm;
        }

        for (int f = 0; f < VC_TR_WAKE_FRAMES; f++) {
            const VC_TR_RingState *rs = &histStates[f][k];
            Vector3 ax = TR_SafeNorm(rs->normal, ax0);
            if (f > 0 && Vector3DotProduct(ax, s_previewWake[k][f - 1].axis) < 0.0f) {
                ax = Vector3Scale(ax, -1.0f);
            }
            TR_ParallelTransportFrame(&u, &v, ax);
            float spd = 0.0f;
            if (f + 1 < VC_TR_WAKE_FRAMES) {
                spd = Vector3Distance(rs->center, histStates[f + 1][k].center) / fmaxf(sampleDt, 1e-4f);
            } else if (f > 0) {
                spd = Vector3Distance(histStates[f - 1][k].center, rs->center) / fmaxf(sampleDt, 1e-4f);
            }
            s_previewWake[k][f] = (VC_TR_WakeFrame){
                .pos    = rs->center,
                .u      = u,
                .v      = v,
                .axis   = ax,
                .radius = rs->radius,
                .speed  = spd,
                .arcLen = arcAcc[f],
                .heat   = rs->heat
            };
        }
    }

    static const float kBurstT[VFX_TEN_RINGS_MODE_COUNT] = {
        0.25f, /* FOREARM first hit */ 0.50f, /* WHIP mid-revolutions */
        0.35f, /* BARRAGE launches */  0.50f, /* SLAM impact */
        0.225f, /* SCATTER burst */    0.30f, /* AEGIS ready */
        0.40f  /* GALE unwind */
    };
    float surgeD = (clampedT - kBurstT[TR_ValidMode(cfg.mode)]) / 0.09f;
    float surge = expf(-surgeD * surgeD);

    /* Synthesize deterministic WebGL2 perimeter wisps & twinkling micro-embers
     * advected smoothly from recent historical ring rims. */
    VC_TR_Wisp previewWisps[64];
    VC_TR_Ember previewEmbers[48];
    int wispCount = 0, emberCount = 0;
    if (!cfg.persistent) {
        unsigned int rng = 1234567u;
        for (int i = 0; i < 64; i++) {
            int k = (i * 7 + 3) % VC_TR_RING_COUNT;
            if (rings[k].heat < 0.14f || rings[k].radius <= 0.01f) continue;
            float wAge = TR_Rand01(&rng) * 0.88f;
            int fIdx = (int)(wAge * (float)(VC_TR_WAKE_FRAMES - 1));
            if (fIdx >= VC_TR_WAKE_FRAMES) fIdx = VC_TR_WAKE_FRAMES - 1;
            const VC_TR_WakeFrame *hf = &s_previewWake[k][fIdx];
            float rad = fmaxf(hf->radius, 0.06f);
            float ang = TR_Rand01(&rng) * 2.0f * PI;
            Vector3 radial = Vector3Add(Vector3Scale(hf->u, cosf(ang)), Vector3Scale(hf->v, sinf(ang)));
            Vector3 tang   = Vector3Add(Vector3Scale(hf->u, -sinf(ang)), Vector3Scale(hf->v, cosf(ang)));
            float drift = wAge * (0.35f + 0.40f * TR_Rand01(&rng)) * rad;
            VC_TR_Wisp *w = &previewWisps[wispCount++];
            w->pos = (Vector3){
                hf->pos.x + radial.x * (rad * 1.08f + drift) + tang.x * (wAge * 0.22f * rad),
                hf->pos.y + radial.y * (rad * 1.08f + drift) + tang.y * (wAge * 0.22f * rad) + wAge * 0.34f * rad,
                hf->pos.z + radial.z * (rad * 1.08f + drift) + tang.z * (wAge * 0.22f * rad)
            };
            w->age     = wAge;
            w->maxLife = 1.0f;
            w->size0   = (0.54f + 0.32f * TR_Rand01(&rng)) * rad;
            w->rot     = TR_Rand01(&rng) * 2.0f * PI + age * (TR_Rand01(&rng) - 0.5f) * 1.6f;
            w->seed    = TR_Rand01(&rng);
            w->active  = true;
        }
        for (int i = 0; i < 48; i++) {
            int k = (i * 3 + 1) % VC_TR_RING_COUNT;
            if (rings[k].heat < 0.14f || rings[k].radius <= 0.01f) continue;
            float eAge = TR_Rand01(&rng) * 0.90f;
            int fIdx = (int)(eAge * (float)(VC_TR_WAKE_FRAMES - 1));
            if (fIdx >= VC_TR_WAKE_FRAMES) fIdx = VC_TR_WAKE_FRAMES - 1;
            const VC_TR_WakeFrame *hf = &s_previewWake[k][fIdx];
            float rad = fmaxf(hf->radius, 0.06f);
            float ang = TR_Rand01(&rng) * 2.0f * PI;
            Vector3 radial = Vector3Add(Vector3Scale(hf->u, cosf(ang)), Vector3Scale(hf->v, sinf(ang)));
            Vector3 tang   = Vector3Add(Vector3Scale(hf->u, -sinf(ang)), Vector3Scale(hf->v, cosf(ang)));
            float drift = eAge * (0.45f + 0.55f * TR_Rand01(&rng)) * rad;
            VC_TR_Ember *e = &previewEmbers[emberCount++];
            e->pos = (Vector3){
                hf->pos.x + radial.x * (rad * 1.085f + drift) + tang.x * (eAge * 0.45f * rad),
                hf->pos.y + radial.y * (rad * 1.085f + drift) + tang.y * (eAge * 0.45f * rad) + eAge * 0.40f * rad,
                hf->pos.z + radial.z * (rad * 1.085f + drift) + tang.z * (eAge * 0.45f * rad)
            };
            e->age     = eAge;
            e->maxLife = 1.0f;
            e->size    = (0.14f + 0.12f * TR_Rand01(&rng)) * rad;
            e->seed    = TR_Rand01(&rng);
            e->active  = true;
        }
    }

    TR_DrawState(&cfg, rings, s_previewWake, VC_TR_WAKE_FRAMES,
                 previewWisps, wispCount, previewEmbers, emberCount,
                 clampedT, age, 1.0f, surge, NULL, 0, cam);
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

void VFX_TenRings_SetProjectile(int handle, int shot, Vector3 pos, bool returning)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst || inst->cfg.mode != VFX_TEN_RINGS_MODE_BARRAGE ||
        shot < 0 || shot >= VC_TR_SHOTS) return;
    VC_TR_Shot *s = &inst->shots[shot];
    if (s->returning) return;
    s->tangent = s->tracked ? TR_SafeNorm(Vector3Subtract(pos, s->pos), s->tangent) : inst->forward;
    s->tracked = true;
    s->pos = pos;
    s->returning = returning;
    if (returning) s->returnStart = inst->elapsed;
}

void VFX_TenRings_TriggerBurst(int handle, Vector3 pos, int sparkCount)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst || sparkCount <= 0) return;
    TR_BurstSparks(inst, pos, sparkCount > 36 ? 36 : sparkCount, 3.6f, 9.81f);
}

void VFX_TenRings_PulseDeflect(int handle, Vector3 hitPos)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst) return;
    inst->deflectTimer = 0.22f;
    inst->deflectPos = hitPos;
    TR_BurstSparks(inst, hitPos, 8, 4.0f, 9.81f);
}

void VFX_TenRings_TriggerSurge(int handle)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst) return;
    inst->surge = 1.0f;
    /* WebGL2 triggerSurgeBurst: burst volumetric wisps + micro-embers + sparks off rims. */
    if (inst->ringsInit) {
        for (int i = 0; i < 30 && i < VC_TR_MAX_WISPS; i++) {
            int k = i % VC_TR_RING_COUNT;
            Vector3 ax = TR_SafeNorm(inst->rings[k].normal, (Vector3){ 0.0f, 1.0f, 0.0f });
            TR_SpawnWispOnRing(&inst->wisps[i], &inst->rings[k], inst->ringU[k], inst->ringV[k],
                               ax, inst->ringVel[k], &inst->rng, true);
        }
        for (int i = 0; i < 24 && i < VC_TR_MAX_EMBERS; i++) {
            int k = i % VC_TR_RING_COUNT;
            TR_SpawnEmberOnRing(&inst->embers[i], &inst->rings[k], inst->ringU[k], inst->ringV[k],
                                inst->ringVel[k], &inst->rng, true);
        }
        for (int k = 0; k < VC_TR_RING_COUNT; k++) {
            TR_BurstSparks(inst, inst->rings[k].center, 2, 2.4f, 1.5f);
        }
    }
}

void VFX_TenRings_SetResonance(int handle, bool enabled)
{
    VC_TR_Inst *inst = TR_Find(handle);
    if (!inst) return;
    inst->resonance = enabled;
    if (enabled) inst->cfg.showArcs = true;
}

void VFX_TenRings_SpawnPulse(Vector3 center, Vector3 normal, VFX_TenRingsPreset preset,
                             float radius, float duration, float intensity, bool inward)
{
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return;
    int slot = -1;
    float maxQ = -1.0f;
    for (int i = 0; i < VC_TR_MAX_PULSES; i++) {
        if (!s_trPulses[i].active) { slot = i; break; }
        float q = s_trPulses[i].duration > 0.0f ? s_trPulses[i].elapsed / s_trPulses[i].duration : 1.0f;
        if (q > maxQ) { maxQ = q; slot = i; }
    }
    if (slot < 0) slot = 0;
    s_trPulses[slot] = (VC_TR_Pulse){
        .active    = true,
        .center    = center,
        .normal    = TR_SafeNorm(normal, (Vector3){ 0.0f, 1.0f, 0.0f }),
        .preset    = TR_ValidPreset(preset),
        .radius    = (isfinite(radius) && radius > 0.05f) ? radius : 1.2f,
        .elapsed   = 0.0f,
        .duration  = (isfinite(duration) && duration > 0.04f) ? duration : 0.25f,
        .intensity = Clamp(isfinite(intensity) ? intensity : 0.75f, 0.1f, 1.5f),
        .inward    = inward
    };
}

static void TR_DrawPulses(void)
{
    bool any = false;
    for (int i = 0; i < VC_TR_MAX_PULSES; i++) {
        if (s_trPulses[i].active) { any = true; break; }
    }
    if (!any) return;
    TR_InitShader();
    if (s_trShader.shader.id == 0) return;

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDrawRenderBatchActive();
    SkillManager_BeginShader(s_trShader.shader);
    int pass4 = 4;
    if (s_trShader.pass >= 0) SetShaderValue(s_trShader.shader, s_trShader.pass, &pass4, SHADER_UNIFORM_INT);
    rlSetTexture(0);

    for (int i = 0; i < VC_TR_MAX_PULSES; i++) {
        const VC_TR_Pulse *pl = &s_trPulses[i];
        if (!pl->active) continue;
        float q = Clamp(pl->elapsed / pl->duration, 0.0f, 1.0f);
        float alpha = pl->inward
            ? (TR_Smooth01(q / 0.20f) * (1.0f - TR_Smooth01((q - 0.82f) / 0.18f)))
            : (TR_Smooth01(q / 0.08f) * powf(1.0f - q, 1.45f));
        if (alpha <= 0.005f) continue;

        float rCur = pl->inward
            ? pl->radius * (0.14f + 0.86f * powf(1.0f - q, 1.85f))
            : pl->radius * (0.14f + 0.86f * (1.0f - powf(1.0f - q, 3.0f)));
        float bandW = Clamp(rCur * 0.18f, 0.08f, 0.42f);
        float rOut = rCur;
        float rIn = fmaxf(0.02f, rCur - bandW);

        const VC_TR_Palette *pal = &k_trPalettes[TR_ValidPreset(pl->preset)];
        float phaseV[4] = { q, pl->elapsed, 1.0f, 0.45f };
        if (s_trShader.phase >= 0) SetShaderValue(s_trShader.shader, s_trShader.phase, phaseV, SHADER_UNIFORM_VEC4);
        if (s_trShader.body >= 0)  SetShaderValue(s_trShader.shader, s_trShader.body,  &pal->body, SHADER_UNIFORM_VEC3);
        if (s_trShader.mid >= 0)   SetShaderValue(s_trShader.shader, s_trShader.mid,   &pal->mid, SHADER_UNIFORM_VEC3);
        if (s_trShader.core >= 0)  SetShaderValue(s_trShader.shader, s_trShader.core,  &pal->core, SHADER_UNIFORM_VEC3);

        Vector3 axis = pl->normal;
        Vector3 u, v;
        VC_PlaneFrame(axis, &u, &v);
        float groundY = VFX_GroundHeightFromMap(pl->center.x, pl->center.z, NULL);
        bool hugGround = (fabsf(axis.y) > 0.85f && isfinite(groundY) && fabsf(pl->center.y - groundY) < 0.32f);

        unsigned char rFlag = pl->inward ? 255 : 0;
        unsigned char gQ    = (unsigned char)(q * 255.0f + 0.5f);
        unsigned char bGain = (unsigned char)(Clamp(pl->intensity / 1.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
        unsigned char aByte = (unsigned char)(Clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);

        rlBegin(RL_QUADS);
        rlNormal3f(axis.x, axis.y, axis.z);
        rlColor4ub(rFlag, gQ, bGain, aByte);
        for (int k = 0; k < VC_TR_RING_SEGS; k++) {
            float a0 = (2.0f * PI / VC_TR_RING_SEGS) * (float)k;
            float a1 = (2.0f * PI / VC_TR_RING_SEGS) * (float)(k + 1);
            Vector3 d0 = Vector3Add(Vector3Scale(u, cosf(a0)), Vector3Scale(v, sinf(a0)));
            Vector3 d1 = Vector3Add(Vector3Scale(u, cosf(a1)), Vector3Scale(v, sinf(a1)));
            Vector3 p0i = Vector3Add(pl->center, Vector3Scale(d0, rIn));
            Vector3 p0o = Vector3Add(pl->center, Vector3Scale(d0, rOut));
            Vector3 p1i = Vector3Add(pl->center, Vector3Scale(d1, rIn));
            Vector3 p1o = Vector3Add(pl->center, Vector3Scale(d1, rOut));
            if (hugGround) {
                p0i.y = VFX_GroundHeightFromMap(p0i.x, p0i.z, NULL) + 0.055f;
                p0o.y = VFX_GroundHeightFromMap(p0o.x, p0o.z, NULL) + 0.055f;
                p1i.y = VFX_GroundHeightFromMap(p1i.x, p1i.z, NULL) + 0.055f;
                p1o.y = VFX_GroundHeightFromMap(p1o.x, p1o.z, NULL) + 0.055f;
            }
            float u0 = (float)k / (float)VC_TR_RING_SEGS;
            float u1 = (float)(k + 1) / (float)VC_TR_RING_SEGS;
            rlCheckRenderBatchLimit(4);
            rlTexCoord2f(u0, 0.0f); rlVertex3f(p0i.x, p0i.y, p0i.z);
            rlTexCoord2f(u1, 0.0f); rlVertex3f(p1i.x, p1i.y, p1i.z);
            rlTexCoord2f(u1, 1.0f); rlVertex3f(p1o.x, p1o.y, p1o.z);
            rlTexCoord2f(u0, 1.0f); rlVertex3f(p0o.x, p0o.y, p0o.z);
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
        float t01 = inst->cfg.persistent ? fmodf(inst->elapsed, inst->duration) / inst->duration
                                         : Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f);
        // Sample directly. A second low-pass filter makes the arm slip and
        // puts the whip and projectile pairs behind their collision volumes.
        Vector3 prevCenters[VC_TR_RING_COUNT];
        bool hadPrev = inst->ringsInit;
        if (hadPrev) {
            for (int k = 0; k < VC_TR_RING_COUNT; k++) prevCenters[k] = inst->rings[k].center;
        }
        TR_EvalRings(&inst->cfg, inst->origin, inst->forward,
                     inst->hasAnchors, inst->rElbow, inst->rHand, inst->lElbow, inst->lHand,
                     t01, inst->elapsed, inst->shots, inst->rings);
        if (hadPrev && dt > 1e-4f) {
            float invDt = 1.0f / dt;
            for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                Vector3 delta = Vector3Subtract(inst->rings[k].center, prevCenters[k]);
                float dist = Vector3Length(delta);
                float spd = dist * invDt;
                if (spd > 85.0f) {
                    inst->ringVel[k] = (Vector3){0};
                    inst->ringSpeed[k] = 0.0f;
                } else {
                    inst->ringVel[k] = Vector3Scale(delta, invDt);
                    inst->ringSpeed[k] = spd;
                    inst->ringArcLen[k] += dist / fmaxf(inst->rings[k].radius, 0.08f);
                }
            }
        } else {
            memset(inst->ringVel, 0, sizeof(inst->ringVel));
            memset(inst->ringSpeed, 0, sizeof(inst->ringSpeed));
        }
        if (inst->deflectTimer > 0.0f) {
            inst->deflectTimer = fmaxf(0.0f, inst->deflectTimer - dt);
            float p = inst->deflectTimer / 0.22f;
            float kick = p * p;
            for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                float d = Vector3Distance(inst->rings[k].center, inst->deflectPos);
                float prox = Clamp(1.0f - d / 1.8f, 0.25f, 1.0f);
                inst->rings[k].center = Vector3Subtract(
                    inst->rings[k].center, Vector3Scale(inst->forward, 0.085f * kick * prox));
                inst->rings[k].heat = fminf(1.0f, inst->rings[k].heat + 0.55f * p * prox);
            }
        }
        if (inst->resonance) {
            for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                inst->rings[k].heat = fminf(1.0f, inst->rings[k].heat + 0.20f);
            }
        }
        if (inst->surge > 0.0f) {
            /* WebGL surge: linear decay 0.72/s; feeds groove heat + shader wave. */
            inst->surge = fmaxf(0.0f, inst->surge - dt * 0.72f);
            for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                inst->rings[k].heat = fminf(1.0f, inst->rings[k].heat + 0.30f * inst->surge);
            }
        }

        /* Parallel-transport each ring's orthonormal frame & shift 22-frame wake history */
        for (int k = 0; k < VC_TR_RING_COUNT; k++) {
            Vector3 ax = TR_SafeNorm(inst->rings[k].normal, (Vector3){ 0.0f, 1.0f, 0.0f });
            if (!inst->wakeInit) {
                VC_PlaneFrame(ax, &inst->ringU[k], &inst->ringV[k]);
            } else {
                if (Vector3DotProduct(ax, inst->wakeHist[k][0].axis) < 0.0f) {
                    ax = Vector3Scale(ax, -1.0f);
                }
                TR_ParallelTransportFrame(&inst->ringU[k], &inst->ringV[k], ax);
            }
            VC_TR_WakeFrame curFrame = {
                .pos    = inst->rings[k].center,
                .u      = inst->ringU[k],
                .v      = inst->ringV[k],
                .axis   = ax,
                .radius = inst->rings[k].radius,
                .speed  = inst->ringSpeed[k],
                .arcLen = inst->ringArcLen[k],
                .heat   = inst->rings[k].heat
            };
            if (!inst->wakeInit) {
                for (int f = 0; f < VC_TR_WAKE_FRAMES; f++) {
                    inst->wakeHist[k][f] = curFrame;
                }
            }
        }
        if (inst->wakeInit) {
            bool legacyZeroQi = (inst->cfg.auraIntensity == 0.0f && inst->cfg.auraReach == 0.0f);
            float wakeLenMult = legacyZeroQi ? 1.0f
                : Clamp(isfinite(inst->cfg.auraReach) ? inst->cfg.auraReach : 1.0f, 0.30f, 2.20f);
            float sampleDt = 0.010f * wakeLenMult;
            inst->wakeAccum += dt;
            int shifts = 0;
            while (inst->wakeAccum >= sampleDt && shifts < 4) {
                inst->wakeAccum -= sampleDt;
                shifts++;
                for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                    for (int f = VC_TR_WAKE_FRAMES - 1; f > 0; f--) {
                        inst->wakeHist[k][f] = inst->wakeHist[k][f - 1];
                    }
                }
            }
            if (inst->wakeAccum > sampleDt * 4.0f) inst->wakeAccum = 0.0f;
            /* Lock frame 0 directly to current ring transform */
            for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                Vector3 ax = TR_SafeNorm(inst->rings[k].normal, inst->wakeHist[k][0].axis);
                if (Vector3DotProduct(ax, inst->wakeHist[k][0].axis) < 0.0f) ax = Vector3Scale(ax, -1.0f);
                inst->wakeHist[k][0] = (VC_TR_WakeFrame){
                    .pos    = inst->rings[k].center,
                    .u      = inst->ringU[k],
                    .v      = inst->ringV[k],
                    .axis   = ax,
                    .radius = inst->rings[k].radius,
                    .speed  = inst->ringSpeed[k],
                    .arcLen = inst->ringArcLen[k],
                    .heat   = inst->rings[k].heat
                };
            }
        }
        inst->wakeInit = true;

        /* Update WebGL2 Layer C volumetric perimeter wisps & Layer D micro-embers */
        {
            int maxFrames, rimSegs, maxWisps, maxEmbers;
            TR_ResolveQiBudgets(&maxFrames, &rimSegs, &maxWisps, &maxEmbers);
            (void)maxFrames; (void)rimSegs;
            if (inst->cfg.persistent) {
                maxWisps = maxWisps / 4;
                maxEmbers = maxEmbers / 4;
            }
            bool legacyZeroQi = (inst->cfg.auraIntensity == 0.0f && inst->cfg.auraReach == 0.0f);
            float qiGain = legacyZeroQi ? 1.0f : Clamp(inst->cfg.auraIntensity, 0.0f, 2.5f);
            float wispDrag  = expf(-dt * 1.7f);
            float emberDrag = expf(-dt * 2.2f);
            float simT = inst->elapsed;

            for (int wIdx = 0; wIdx < maxWisps; wIdx++) {
                VC_TR_Wisp *w = &inst->wisps[wIdx];
                if (w->active) w->age += dt / fmaxf(w->maxLife, 0.08f);
                if (!w->active || w->age >= 1.0f) {
                    if (qiGain > 0.02f && !inst->stopping) {
                        int k = (wIdx * 3 + (int)(TR_Rand01(&inst->rng) * (float)VC_TR_RING_COUNT)) % VC_TR_RING_COUNT;
                        if (inst->rings[k].heat + inst->surge * 0.45f > 0.12f) {
                            TR_SpawnWispOnRing(w, &inst->rings[k], inst->ringU[k], inst->ringV[k],
                                               inst->wakeHist[k][0].axis, inst->ringVel[k], &inst->rng, false);
                            if (!inst->particlesSeeded) w->age = TR_Rand01(&inst->rng);
                        } else {
                            w->active = false;
                        }
                    } else {
                        w->active = false;
                    }
                }
                if (w->active) {
                    float scaleM = 0.24f * dt;
                    w->vel.x = w->vel.x * wispDrag + sinf(simT * 2.0f + w->seed * 25.0f) * scaleM;
                    w->vel.y = w->vel.y * wispDrag + 0.14f * dt;
                    w->vel.z = w->vel.z * wispDrag + cosf(simT * 1.8f + w->seed * 31.0f) * scaleM;
                    w->pos = Vector3Add(w->pos, Vector3Scale(w->vel, dt));
                    w->rot += w->rotSpeed * dt;
                }
            }

            for (int eIdx = 0; eIdx < maxEmbers; eIdx++) {
                VC_TR_Ember *e = &inst->embers[eIdx];
                if (e->active) e->age += dt / fmaxf(e->maxLife, 0.08f);
                if (!e->active || e->age >= 1.0f) {
                    if (qiGain > 0.02f && !inst->stopping) {
                        int k = (eIdx * 7 + (int)(TR_Rand01(&inst->rng) * (float)VC_TR_RING_COUNT)) % VC_TR_RING_COUNT;
                        if (inst->rings[k].heat + inst->surge * 0.45f > 0.12f) {
                            TR_SpawnEmberOnRing(e, &inst->rings[k], inst->ringU[k], inst->ringV[k],
                                                inst->ringVel[k], &inst->rng, false);
                            if (!inst->particlesSeeded) e->age = TR_Rand01(&inst->rng);
                        } else {
                            e->active = false;
                        }
                    } else {
                        e->active = false;
                    }
                }
                if (e->active) {
                    float sw = 0.16f * dt;
                    e->vel.x = e->vel.x * emberDrag + sinf(simT * 3.2f + e->seed * 40.0f) * sw;
                    e->vel.y = e->vel.y * emberDrag + 0.12f * dt;
                    e->vel.z = e->vel.z * emberDrag + cosf(simT * 2.9f + e->seed * 47.0f) * sw;
                    e->pos = Vector3Add(e->pos, Vector3Scale(e->vel, dt));
                }
            }
            inst->particlesSeeded = true;
        }
        inst->ringsInit = true;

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
    for (int i = 0; i < VC_TR_MAX_PULSES; i++) {
        if (!s_trPulses[i].active) continue;
        s_trPulses[i].elapsed += dt;
        if (s_trPulses[i].elapsed >= s_trPulses[i].duration) s_trPulses[i].active = false;
    }
}

static void VC_TenRings_Draw3D(Camera3D cam)
{
    TR_DrawPulses();
    for (int i = 0; i < VC_TR_MAX_INST; i++) {
        const VC_TR_Inst *inst = &s_trPool[i];
        if (!inst->active || !inst->ringsInit) continue;
        float t01 = Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f);
        float fade = inst->stopping ? Clamp(inst->fadeTimer / 0.22f, 0.0f, 1.0f) : 1.0f;
        TR_DrawState(&inst->cfg, inst->rings, inst->wakeInit ? inst->wakeHist : NULL,
                     VC_TR_WAKE_FRAMES, inst->wisps, VC_TR_MAX_WISPS,
                     inst->embers, VC_TR_MAX_EMBERS,
                     t01, inst->elapsed, fade, inst->surge, inst->sparks, inst->sparkCount, cam);
    }
}

#endif /* VC_METAL_TEN_RINGS_INL */
