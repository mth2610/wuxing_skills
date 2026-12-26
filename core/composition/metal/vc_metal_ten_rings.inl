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
#define VC_TR_RING_SEGS    48
#define VC_TR_MAX_INST     12
#define VC_TR_MAX_SPARKS   72
#define VC_TR_MAX_PULSES   16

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
    float   shedAcc;   /* rim-wisp shedding accumulator (WebGL spawnWispOnRim) */
    unsigned int rng;
    VC_TR_RingState rings[VC_TR_RING_COUNT];
    bool    ringsInit;
    float   deflectTimer;
    Vector3 deflectPos;
    bool    resonance;
    VC_TR_Spark sparks[VC_TR_MAX_SPARKS];
    int     sparkCount;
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
        .mode        = TR_ValidMode(mode),
        .preset      = TR_ValidPreset(preset),
        .radiusScale = 1.0f,
        .range       = 5.2f,
        .duration    = 1.25f,
        .intensity   = preset == VFX_TEN_RINGS_HAN_THIET ? 1.0f : 1.15f,
        .bloomBoost  = preset == VFX_TEN_RINGS_HAN_THIET ? 0.50f : 1.15f,
        .showArcs    = true,
        .seed        = 0.0f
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

/* WebGL spawnWispOnRim: a buoyant ember born on the rim, thrown radially and
 * along the spin tangent, then rising (negative gravity = buoyant drift). */
static void TR_ShedRimWisp(VC_TR_Inst *inst, const VC_TR_RingState *ring, float sideSign)
{
    Vector3 axis = TR_SafeNorm(ring->normal, (Vector3){ 0.0f, 1.0f, 0.0f });
    Vector3 u, v;
    VC_PlaneFrame(axis, &u, &v);
    float a = TR_Rand01(&inst->rng) * 2.0f * PI;
    Vector3 radial = Vector3Add(Vector3Scale(u, cosf(a)), Vector3Scale(v, sinf(a)));
    Vector3 tangent = Vector3Add(Vector3Scale(u, -sinf(a)), Vector3Scale(v, cosf(a)));
    Vector3 pos = Vector3Add(ring->center,
                  Vector3Scale(radial, ring->radius + ring->halfW * 0.6f));
    Vector3 vel = Vector3Add(Vector3Scale(radial, 0.30f + 0.50f * TR_Rand01(&inst->rng)),
                  Vector3Add(Vector3Scale(tangent, sideSign * (0.35f + 0.40f * TR_Rand01(&inst->rng))),
                             (Vector3){ 0.0f, 0.50f + 0.45f * TR_Rand01(&inst->rng), 0.0f }));
    TR_SpawnSpark(inst, pos, vel, 0.30f + 0.35f * TR_Rand01(&inst->rng), -1.4f);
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

static void TR_DrawState(const VFX_TenRingsConfig *cfg, const VC_TR_RingState rings[VC_TR_RING_COUNT],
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

    /* No ribbon-trail wake: bands, tension filaments and sparks only. */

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

    /* Pass 2: Velocity-stretched spark streaks */
    if (sparks && sparkCount > 0) {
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
                 clampedT, age, NULL, rings);

    /* Stateless preview mirrors the live surge flash at each mode's burst
     * moment and synthesises the rim-shed embers the update loop would own. */
    static const float kBurstT[VFX_TEN_RINGS_MODE_COUNT] = {
        0.25f, /* FOREARM first hit */ 0.50f, /* WHIP mid-revolutions */
        0.35f, /* BARRAGE launches */  0.50f, /* SLAM impact */
        0.225f, /* SCATTER burst */    0.30f, /* AEGIS ready */
        0.40f  /* GALE unwind */
    };
    float surgeD = (clampedT - kBurstT[TR_ValidMode(cfg.mode)]) / 0.09f;
    float surge = expf(-surgeD * surgeD);

    VC_TR_Spark sparks[18];
    int sparkCount = 0;
    if (!cfg.persistent) {
        unsigned int rng = 1234567u;
        for (int i = 0; i < 18; i++) {
            const VC_TR_RingState *ring = &rings[(i * 7 + 3) % VC_TR_RING_COUNT];
            if (ring->heat < 0.20f || ring->radius <= 0.01f) continue;
            Vector3 axis = TR_SafeNorm(ring->normal, (Vector3){ 0.0f, 1.0f, 0.0f });
            Vector3 u, v;
            VC_PlaneFrame(axis, &u, &v);
            float a = TR_Rand01(&rng) * 2.0f * PI;
            Vector3 radial = Vector3Add(Vector3Scale(u, cosf(a)), Vector3Scale(v, sinf(a)));
            Vector3 tangent = Vector3Add(Vector3Scale(u, -sinf(a)), Vector3Scale(v, cosf(a)));
            float sideSign = ((i * 7 + 3) % VC_TR_RING_COUNT) >= VC_TR_SHOTS ? -1.0f : 1.0f;
            VC_TR_Spark *sp = &sparks[sparkCount++];
            sp->pos = Vector3Add(ring->center, Vector3Scale(radial, ring->radius + ring->halfW * 0.6f
                                          + (0.10f + 0.35f * TR_Rand01(&rng))));
            sp->vel = Vector3Add(Vector3Scale(radial, 0.7f + 0.8f * TR_Rand01(&rng)),
                                 Vector3Add(Vector3Scale(tangent, sideSign * (0.5f + 0.6f * TR_Rand01(&rng))),
                                            (Vector3){ 0.0f, 0.6f + 0.5f * TR_Rand01(&rng), 0.0f }));
            sp->maxLife = 0.40f;
            sp->life = sp->maxLife * (0.35f + 0.65f * TR_Rand01(&rng));
            sp->gravity = -1.4f;
        }
    }
    TR_DrawState(&cfg, rings, clampedT, age, 1.0f, surge, sparks, sparkCount, cam);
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
    /* WebGL triggerSurgeBurst: every rim throws embers outward at surge start. */
    if (inst->ringsInit) {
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
        TR_EvalRings(&inst->cfg, inst->origin, inst->forward,
                     inst->hasAnchors, inst->rElbow, inst->rHand, inst->lElbow, inst->lHand,
                     t01, inst->elapsed, inst->shots, inst->rings);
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
        {
            /* WebGL rim wisps: hot rings continuously shed buoyant embers;
             * rate follows peak ring heat (worn pose sheds sparsely). */
            float maxHeat = 0.0f;
            for (int k = 0; k < VC_TR_RING_COUNT; k++) {
                maxHeat = fmaxf(maxHeat, inst->rings[k].heat);
            }
            float shedRate = (1.5f + 26.0f * maxHeat * maxHeat)
                           * (inst->cfg.persistent ? 0.35f : 1.0f);
            inst->shedAcc += dt * shedRate;
            while (inst->shedAcc >= 1.0f) {
                inst->shedAcc -= 1.0f;
                int idx = (int)(TR_Rand01(&inst->rng) * (float)VC_TR_RING_COUNT) % VC_TR_RING_COUNT;
                if (inst->rings[idx].heat < 0.15f) continue;
                TR_ShedRimWisp(inst, &inst->rings[idx], idx >= VC_TR_SHOTS ? -1.0f : 1.0f);
            }
            if (inst->shedAcc > 4.0f) inst->shedAcc = 4.0f;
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
        TR_DrawState(&inst->cfg, inst->rings,
                     t01, inst->elapsed, fade, inst->surge, inst->sparks, inst->sparkCount, cam);
    }
}

#endif /* VC_METAL_TEN_RINGS_INL */
