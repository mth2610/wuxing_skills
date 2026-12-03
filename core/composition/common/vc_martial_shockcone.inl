// ── Shared Martial Primitive: Directional 3D Pressure / Qi Shock-Cone ──────────
// AAA multi-layer aerodynamic Mach/Qi shock-cone for close-combat punches,
// palm blasts, sword-qi thrusts, flying kicks, and shoulder rams.
//   Layer 0: Sculpted ogive-bell pressure shell (Fresnel-feathered, ragged wake)
//   Layer 1: Inner high-velocity qi vortex funnel
//   Layer 2: Staggered trailing Mach condensation collars
//   Layer 3: Directional kinetic qi streaks / velocity needles
// Dual-pass BODY + EMISSION (bright-background compliant), zero heap alloc.

#define VC_SHOCKCONE_MAX       12
#define VC_SHOCKCONE_SLICES    36
#define VC_SHOCKCONE_RINGS     14
#define VC_SHOCKCONE_IN_SLICES 28
#define VC_SHOCKCONE_IN_RINGS  10
#define VC_SHOCKCONE_RING_SL   32
#define VC_SHOCKCONE_RING_RD   6
#define VC_SHOCKCONE_STREAKS   14

typedef struct {
    bool active;
    Vector3 origin;
    Vector3 dir;
    VFX_MartialShockConeConfig cfg;
    float elapsed;
    float duration;
    unsigned int seed;
} VC_MartialShockConeInst;

typedef struct {
    Shader shader;
    int bodyColor;
    int glowColor;
    int coreColor;
    int opacity;
    int emission;
    int t01;
    int seed;
    int premultiply;
    int swirl;
    int layer;
    int preset;
} VC_ShockConeShader;

static VC_MartialShockConeInst s_shockCones[VC_SHOCKCONE_MAX] = {0};
static VC_ShockConeShader s_shockConeShader = {0};
static VFX_MartialShockConeConfig s_liveShockConeCfg;
static bool s_liveShockConeInit = false;
static unsigned int s_shockConeSeedSalt = 1u;

static const char *const k_shockConePresetNames[VFX_SHOCKCONE_PRESET_COUNT] = {
    "MACH PUNCH",
    "QI VORTEX",
    "CONCUSSIVE BREAKER"
};

static const char *const k_shockConeMatNames[] = {
    "FIRE", "WATER", "WOOD", "METAL", "EARTH", "LIGHTNING", "VOID"
};

const char *VFX_MartialShockConePreset_Name(VFX_MartialShockConePreset preset)
{
    if ((int)preset < 0 || preset >= VFX_SHOCKCONE_PRESET_COUNT)
        return k_shockConePresetNames[0];
    return k_shockConePresetNames[preset];
}

VFX_MartialShockConeConfig VFX_MartialShockCone_DefaultConfig(void)
{
    VFX_MartialShockConeConfig cfg = {
        .preset = VFX_SHOCKCONE_MACH_PUNCH,
        .material = VC_MAT_METAL,
        .length = 2.65f,
        .maxRadius = 0.95f,
        .intensity = 1.0f,
        .swirl = 1.0f,
        .showRings = true,
        .showStreaks = true
    };
    return cfg;
}

void VFX_MartialShockCone_ApplyPreset(VFX_MartialShockConeConfig *cfg, VFX_MartialShockConePreset preset)
{
    if (!cfg) return;
    if ((int)preset < 0 || preset >= VFX_SHOCKCONE_PRESET_COUNT)
        preset = VFX_SHOCKCONE_MACH_PUNCH;
    cfg->preset = preset;
    switch (preset) {
        case VFX_SHOCKCONE_QI_VORTEX:
            cfg->material = VC_MAT_FIRE;
            cfg->length = 3.0f;
            cfg->maxRadius = 0.88f;
            cfg->intensity = 1.15f;
            cfg->swirl = 1.35f;
            cfg->showRings = true;
            cfg->showStreaks = true;
            break;
        case VFX_SHOCKCONE_CONCUSSIVE_BREAKER:
            cfg->material = VC_MAT_EARTH;
            cfg->length = 2.35f;
            cfg->maxRadius = 1.15f;
            cfg->intensity = 1.05f;
            cfg->swirl = 0.65f;
            cfg->showRings = true;
            cfg->showStreaks = true;
            break;
        case VFX_SHOCKCONE_MACH_PUNCH:
        default:
            cfg->material = VC_MAT_METAL;
            cfg->length = 2.65f;
            cfg->maxRadius = 0.95f;
            cfg->intensity = 1.0f;
            cfg->swirl = 1.0f;
            cfg->showRings = true;
            cfg->showStreaks = true;
            break;
    }
}

VFX_MartialShockConeConfig *VFX_MartialShockCone_GetLiveConfig(void)
{
    if (!s_liveShockConeInit) {
        s_liveShockConeCfg = VFX_MartialShockCone_DefaultConfig();
        VFX_MartialShockCone_ApplyPreset(&s_liveShockConeCfg, s_liveShockConeCfg.preset);
        s_liveShockConeInit = true;
    }
    return &s_liveShockConeCfg;
}

int VFX_MartialShockCone_GetParams(VFX_MartialShockConeConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Preset", .group = "Shock Cone", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->preset, .minInt = 0, .maxInt = (int)VFX_SHOCKCONE_PRESET_COUNT - 1,
            .enumNames = k_shockConePresetNames, .enumCount = (int)VFX_SHOCKCONE_PRESET_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Element", .group = "Shock Cone", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->material, .minInt = 0, .maxInt = 6,
            .enumNames = k_shockConeMatNames, .enumCount = 7
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Length", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->length, .minFloat = 0.8f, .maxFloat = 5.0f, .stepFloat = 0.15f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Max Radius", .group = "Shape", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->maxRadius, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Intensity", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->intensity, .minFloat = 0.3f, .maxFloat = 2.2f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->swirl, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Mach Rings", .group = "Layers", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->showRings
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Qi Streaks", .group = "Layers", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->showStreaks
        };
    }
    return n;
}

static void MSC_InitShader(void)
{
    if (s_shockConeShader.shader.id != 0) return;
    s_shockConeShader.shader = ResourceManager_LoadShader("core/shaders/martial_shockcone.vs",
                                                          "core/shaders/martial_shockcone.fs");
    if (s_shockConeShader.shader.id == 0) return;
    s_shockConeShader.bodyColor   = GetShaderLocation(s_shockConeShader.shader, "u_bodyColor");
    s_shockConeShader.glowColor   = GetShaderLocation(s_shockConeShader.shader, "u_glowColor");
    s_shockConeShader.coreColor   = GetShaderLocation(s_shockConeShader.shader, "u_coreColor");
    s_shockConeShader.opacity     = GetShaderLocation(s_shockConeShader.shader, "u_opacity");
    s_shockConeShader.emission    = GetShaderLocation(s_shockConeShader.shader, "u_emission");
    s_shockConeShader.t01         = GetShaderLocation(s_shockConeShader.shader, "u_t01");
    s_shockConeShader.seed        = GetShaderLocation(s_shockConeShader.shader, "u_seed");
    s_shockConeShader.premultiply = GetShaderLocation(s_shockConeShader.shader, "u_premultiply");
    s_shockConeShader.swirl       = GetShaderLocation(s_shockConeShader.shader, "u_swirl");
    s_shockConeShader.layer       = GetShaderLocation(s_shockConeShader.shader, "u_layer");
    s_shockConeShader.preset      = GetShaderLocation(s_shockConeShader.shader, "u_preset");
}

static bool MSC_HasShader(void)
{
    return s_shockConeShader.shader.id != 0 &&
           s_shockConeShader.bodyColor >= 0 &&
           s_shockConeShader.glowColor >= 0 &&
           s_shockConeShader.opacity >= 0 &&
           s_shockConeShader.t01 >= 0 &&
           s_shockConeShader.layer >= 0;
}

static void MSC_SetUniforms(const VFX_ElementMaterial *m, float opacity, float emission,
                            float t01, float seed, float premultiply, float swirl,
                            int layer, int preset)
{
    Vector4 body = ColorNormalize(m->body);
    Vector4 glow = ColorNormalize(m->glow);
    Vector4 core = ColorNormalize(VC_Whiten(m->glow, 0.58f));

    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.bodyColor, &body, SHADER_UNIFORM_VEC4);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.glowColor, &glow, SHADER_UNIFORM_VEC4);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.coreColor, &core, SHADER_UNIFORM_VEC4);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.opacity, &opacity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.emission, &emission, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.t01, &t01, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.seed, &seed, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.premultiply, &premultiply, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.swirl, &swirl, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.layer, &layer, SHADER_UNIFORM_INT);
    SetShaderValue(s_shockConeShader.shader, s_shockConeShader.preset, &preset, SHADER_UNIFORM_INT);
}

static inline unsigned char MSC_PackUnit(float v)
{
    float c = Clamp(v * 0.5f + 0.5f, 0.0f, 1.0f);
    return (unsigned char)(c * 255.0f + 0.5f);
}

static inline void MSC_EmitVertex(Vector3 pos, Vector3 normal, float u, float v, float weight)
{
    unsigned char w = (unsigned char)(Clamp(weight, 0.0f, 1.0f) * 255.0f + 0.5f);
    rlColor4ub(MSC_PackUnit(normal.x), MSC_PackUnit(normal.y), MSC_PackUnit(normal.z), w);
    rlTexCoord2f(u, v);
    rlVertex3f(pos.x, pos.y, pos.z);
}

// Sculpted aerodynamic parabolic bow-dome profile: broad rounded supersonic nose
// at v=0, curving smoothly into a flared bell toward v=1 (never a sharp triangle).
static void MSC_EvalShellProfile(float v, float len, float maxRad, bool isInner,
                                 float *outZ, float *outR)
{
    float vc = Clamp(v, 0.0f, 1.0f);
    // Parabolic front dome: z retreats slowly at the nose, faster down the skirt.
    *outZ = len * (1.0f - powf(vc, isInner ? 1.05f : 1.12f));
    float noseEnd = isInner ? 0.20f : 0.26f;
    float noseShoulder = isInner ? 0.42f : 0.56f;
    float rNorm;
    if (vc < noseEnd) {
        float nv = vc / noseEnd;
        rNorm = 0.05f + (noseShoulder - 0.05f) * sinf(nv * PI * 0.5f);
    } else {
        float w = (vc - noseEnd) / (1.0f - noseEnd);
        float flareExp = isInner ? 0.68f : 0.52f;
        rNorm = noseShoulder + (1.0f - noseShoulder) * powf(w, flareExp);
        if (!isInner) rNorm += 0.10f * w * w;
    }
    *outR = maxRad * rNorm;
}

static void MSC_DrawSculptedShell(Vector3 apex, Vector3 d, Vector3 right, Vector3 up,
                                  float len, float maxRad, int slices, int rings,
                                  bool isInner, float billowAmp, float phase, float weight)
{
    float zRing[VC_SHOCKCONE_RINGS + 1];
    float rRing[VC_SHOCKCONE_RINGS + 1];
    float dZ[VC_SHOCKCONE_RINGS + 1];
    float dR[VC_SHOCKCONE_RINGS + 1];

    for (int r = 0; r <= rings; r++) {
        float v = (float)r / (float)rings;
        MSC_EvalShellProfile(v, len, maxRad, isInner, &zRing[r], &rRing[r]);
    }
    for (int r = 0; r <= rings; r++) {
        int r0 = (r > 0) ? r - 1 : 0;
        int r1 = (r < rings) ? r + 1 : rings;
        dZ[r] = zRing[r1] - zRing[r0];
        dR[r] = rRing[r1] - rRing[r0];
    }

    rlBegin(RL_QUADS);
    for (int r = 0; r < rings; r++) {
        float v0 = (float)r / (float)rings;
        float v1 = (float)(r + 1) / (float)rings;

        for (int s = 0; s < slices; s++) {
            float u0 = (float)s / (float)slices;
            float u1 = (float)(s + 1) / (float)slices;
            float a0 = u0 * 2.0f * PI;
            float a1 = u1 * 2.0f * PI;

            Vector3 off0 = Vector3Add(Vector3Scale(right, cosf(a0)), Vector3Scale(up, sinf(a0)));
            Vector3 off1 = Vector3Add(Vector3Scale(right, cosf(a1)), Vector3Scale(up, sinf(a1)));

            float m0 = 1.0f + billowAmp * (0.58f * sinf(a0 * 5.0f + phase) + 0.42f * sinf(a0 * 9.0f - phase * 1.6f));
            float m1 = 1.0f + billowAmp * (0.58f * sinf(a1 * 5.0f + phase) + 0.42f * sinf(a1 * 9.0f - phase * 1.6f));

            float rad00 = rRing[r] * (1.0f + (m0 - 1.0f) * v0);
            float rad01 = rRing[r] * (1.0f + (m1 - 1.0f) * v0);
            float rad10 = rRing[r + 1] * (1.0f + (m0 - 1.0f) * v1);
            float rad11 = rRing[r + 1] * (1.0f + (m1 - 1.0f) * v1);

            Vector3 c0 = Vector3Add(apex, Vector3Scale(d, zRing[r]));
            Vector3 c1 = Vector3Add(apex, Vector3Scale(d, zRing[r + 1]));

            Vector3 p00 = Vector3Add(c0, Vector3Scale(off0, rad00));
            Vector3 p01 = Vector3Add(c0, Vector3Scale(off1, rad01));
            Vector3 p11 = Vector3Add(c1, Vector3Scale(off1, rad11));
            Vector3 p10 = Vector3Add(c1, Vector3Scale(off0, rad10));

            // Outward analytical normal: tangent along v is (off * dR + d * dZ)
            Vector3 n00 = Vector3Normalize(Vector3Add(Vector3Scale(off0, -dZ[r]), Vector3Scale(d, dR[r])));
            Vector3 n01 = Vector3Normalize(Vector3Add(Vector3Scale(off1, -dZ[r]), Vector3Scale(d, dR[r])));
            Vector3 n11 = Vector3Normalize(Vector3Add(Vector3Scale(off1, -dZ[r + 1]), Vector3Scale(d, dR[r + 1])));
            Vector3 n10 = Vector3Normalize(Vector3Add(Vector3Scale(off0, -dZ[r + 1]), Vector3Scale(d, dR[r + 1])));

            MSC_EmitVertex(p00, n00, u0, v0, weight);
            MSC_EmitVertex(p01, n01, u1, v0, weight);
            MSC_EmitVertex(p11, n11, u1, v1, weight);
            MSC_EmitVertex(p10, n10, u0, v1, weight);
        }
    }
    rlEnd();
}

// Flared Prandtl-Glauert condensation collar riding along the shock tunnel.
static void MSC_DrawMachCollar(Vector3 center, Vector3 d, Vector3 right, Vector3 up,
                               float innerRad, float outerRad, float sweepBack,
                               float phase, float weight)
{
    const int slices = VC_SHOCKCONE_RING_SL;
    const int radials = VC_SHOCKCONE_RING_RD;

    rlBegin(RL_QUADS);
    for (int r = 0; r < radials; r++) {
        float v0 = (float)r / (float)radials;
        float v1 = (float)(r + 1) / (float)radials;

        // Curved lip profile: flares outward and curves gently backward.
        float rad0 = innerRad + (outerRad - innerRad) * powf(v0, 0.85f);
        float rad1 = innerRad + (outerRad - innerRad) * powf(v1, 0.85f);
        float z0 = -sweepBack * powf(v0, 1.35f) + sweepBack * 0.14f * sinf(v0 * PI);
        float z1 = -sweepBack * powf(v1, 1.35f) + sweepBack * 0.14f * sinf(v1 * PI);

        for (int s = 0; s < slices; s++) {
            float u0 = (float)s / (float)slices;
            float u1 = (float)(s + 1) / (float)slices;
            float a0 = u0 * 2.0f * PI;
            float a1 = u1 * 2.0f * PI;

            Vector3 off0 = Vector3Add(Vector3Scale(right, cosf(a0)), Vector3Scale(up, sinf(a0)));
            Vector3 off1 = Vector3Add(Vector3Scale(right, cosf(a1)), Vector3Scale(up, sinf(a1)));

            float b0 = 1.0f + 0.06f * sinf(a0 * 7.0f + phase);
            float b1 = 1.0f + 0.06f * sinf(a1 * 7.0f + phase);

            Vector3 p00 = Vector3Add(Vector3Add(center, Vector3Scale(d, z0)), Vector3Scale(off0, rad0 * b0));
            Vector3 p01 = Vector3Add(Vector3Add(center, Vector3Scale(d, z0)), Vector3Scale(off1, rad0 * b1));
            Vector3 p11 = Vector3Add(Vector3Add(center, Vector3Scale(d, z1)), Vector3Scale(off1, rad1 * b1));
            Vector3 p10 = Vector3Add(Vector3Add(center, Vector3Scale(d, z1)), Vector3Scale(off0, rad1 * b0));

            Vector3 n0 = Vector3Normalize(Vector3Add(Vector3Scale(d, 0.82f), Vector3Scale(off0, 0.57f)));
            Vector3 n1 = Vector3Normalize(Vector3Add(Vector3Scale(d, 0.82f), Vector3Scale(off1, 0.57f)));

            MSC_EmitVertex(p00, n0, u0, v0, weight);
            MSC_EmitVertex(p01, n1, u1, v0, weight);
            MSC_EmitVertex(p11, n1, u1, v1, weight);
            MSC_EmitVertex(p10, n0, u0, v1, weight);
        }
    }
    rlEnd();
}

// Deterministic high-velocity qi needles / kinetic streaks around the cone envelope.
static void MSC_DrawKineticStreaks(Vector3 apex, Vector3 d, Vector3 right, Vector3 up,
                                   float curLen, float curRad, float t01, unsigned int seed,
                                   float weight)
{
    rlBegin(RL_QUADS);
    for (int k = 0; k < VC_SHOCKCONE_STREAKS; k++) {
        unsigned int h = (seed * 747796405u + (unsigned int)k * 2891336453u + 13u);
        h ^= h >> 16;
        float r0 = (float)(h & 0xFFFFu) / 65535.0f;
        float r1 = (float)((h >> 16) & 0xFFFFu) / 65535.0f;

        float ang = ((float)k + r0 * 0.72f) / (float)VC_SHOCKCONE_STREAKS * 2.0f * PI;
        Vector3 radDir = Vector3Add(Vector3Scale(right, cosf(ang)), Vector3Scale(up, sinf(ang)));
        Vector3 tanDir = Vector3CrossProduct(d, radDir);

        float localT = Clamp((t01 - r1 * 0.14f) / 0.86f, 0.0f, 1.0f);
        if (localT <= 0.01f || localT >= 0.99f) continue;

        float streakFade = sinf(localT * PI) * weight * 0.78f;
        float headV = 0.18f + localT * (0.48f + 0.24f * r0);
        float streakLen = curLen * (0.20f + 0.16f * r1);
        float halfW = curRad * (0.024f + 0.016f * r0);

        float headZ, headR;
        MSC_EvalShellProfile(Clamp(headV, 0.0f, 1.0f), curLen, curRad * (0.98f + 0.14f * r1), false, &headZ, &headR);

        // Streak hugs the parabolic wake tangent smoothly instead of poking out like stiff sticks.
        float tailV = Clamp(headV + 0.24f, 0.0f, 1.0f);
        float tailZ, tailR;
        MSC_EvalShellProfile(tailV, curLen, curRad * (1.04f + 0.16f * r1), false, &tailZ, &tailR);
        Vector3 headPos = Vector3Add(Vector3Add(apex, Vector3Scale(d, headZ)), Vector3Scale(radDir, headR));
        Vector3 rawTail = Vector3Add(Vector3Add(apex, Vector3Scale(d, tailZ)), Vector3Scale(radDir, tailR));
        Vector3 streakAxis = Vector3Normalize(Vector3Subtract(headPos, rawTail));
        Vector3 tailPos = Vector3Subtract(headPos, Vector3Scale(streakAxis, streakLen));

        // Crossed twin quads so streaks read sharply from every camera angle.
        Vector3 sideA = Vector3Scale(tanDir, halfW);
        Vector3 sideB = Vector3Scale(Vector3Normalize(Vector3CrossProduct(streakAxis, tanDir)), halfW);

        for (int q = 0; q < 2; q++) {
            Vector3 side = (q == 0) ? sideA : sideB;
            Vector3 norm = (q == 0) ? Vector3Normalize(sideB) : tanDir;
            Vector3 hL = Vector3Subtract(headPos, side);
            Vector3 hR = Vector3Add(headPos, side);
            Vector3 tR = Vector3Add(tailPos, side);
            Vector3 tL = Vector3Subtract(tailPos, side);

            MSC_EmitVertex(hL, norm, 0.0f, 0.0f, streakFade);
            MSC_EmitVertex(hR, norm, 1.0f, 0.0f, streakFade);
            MSC_EmitVertex(tR, norm, 1.0f, 1.0f, streakFade);
            MSC_EmitVertex(tL, norm, 0.0f, 1.0f, streakFade);
        }
    }
    rlEnd();
}

void VFX_ComposeMartialShockConeEx(Vector3 origin, Vector3 dir, float t01,
                                   const VFX_MartialShockConeConfig *cfg, unsigned int seed)
{
    MSC_InitShader();
    if (t01 <= 0.002f || t01 >= 0.998f) return;

    VFX_MartialShockConeConfig c = cfg ? *cfg : VFX_MartialShockCone_DefaultConfig();
    if (c.length < 0.2f) c.length = 2.2f;
    if (c.maxRadius < 0.1f) c.maxRadius = 0.85f;
    if (c.intensity < 0.05f) c.intensity = 1.0f;

    float ease = 1.0f - powf(1.0f - t01, 2.6f);
    float arrive = Clamp(t01 / 0.10f, 0.0f, 1.0f);
    float decay = powf(Clamp(1.0f - t01, 0.0f, 1.0f), 1.35f);
    float fade = arrive * decay * c.intensity;
    if (fade <= 0.006f) return;

    const VFX_ElementMaterial *m = VFX_Material(c.material);
    Vector3 d = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    Vector3 ref = (fabsf(d.y) < 0.95f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 right = Vector3Normalize(Vector3CrossProduct(ref, d));
    Vector3 up    = Vector3CrossProduct(d, right);

    float curLen = c.length * (0.38f + 0.62f * ease);
    float curRad = c.maxRadius * (0.48f + 0.52f * ease);
    Vector3 apex = Vector3Add(origin, Vector3Scale(d, curLen * 0.24f * ease));

    float fSeed = fmodf((float)(seed & 0xFFFFu) * 0.6180339f + 1.3f, 23.0f);
    float phase = fSeed + t01 * 2.8f;
    float billowAmp = (c.preset == VFX_SHOCKCONE_CONCUSSIVE_BREAKER) ? 0.11f : 0.065f;
    float emissionGain = (c.preset == VFX_SHOCKCONE_QI_VORTEX) ? 3.2f :
                         ((c.preset == VFX_SHOCKCONE_CONCUSSIVE_BREAKER) ? 2.1f : 2.6f);
    emissionGain *= c.intensity;

    bool shaded = MSC_HasShader();

    for (int pass = 0; pass < 2; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        float passOpacity = (pass == 0) ? (fade * 0.92f) : (fade * 0.95f);
        float premul = (pass == 0) ? 0.0f : 1.0f;

        if (shaded) {
            SkillManager_BeginShader(s_shockConeShader.shader);

            // Layer 0: Outer aerodynamic sculpted pressure bell
            MSC_SetUniforms(m, passOpacity, emissionGain, t01, fSeed, premul, c.swirl, 0, (int)c.preset);
            MSC_DrawSculptedShell(apex, d, right, up, curLen, curRad,
                                  VC_SHOCKCONE_SLICES, VC_SHOCKCONE_RINGS,
                                  false, billowAmp, phase, 1.0f);
            rlDrawRenderBatchActive();

            // Layer 1: Inner high-velocity qi vortex core
            MSC_SetUniforms(m, passOpacity * 0.90f, emissionGain * 1.18f, t01, fSeed + 7.1f, premul, c.swirl * 1.25f, 1, (int)c.preset);
            MSC_DrawSculptedShell(Vector3Add(apex, Vector3Scale(d, curLen * 0.04f)), d, right, up,
                                  curLen * 1.04f, curRad * 0.48f,
                                  VC_SHOCKCONE_IN_SLICES, VC_SHOCKCONE_IN_RINGS,
                                  true, billowAmp * 0.55f, -phase * 1.4f, 0.92f);
            rlDrawRenderBatchActive();

            // Layer 2: Staggered trailing Mach condensation collars
            if (c.showRings) {
                MSC_SetUniforms(m, passOpacity * 0.86f, emissionGain * 0.88f, t01, fSeed + 13.7f, premul, c.swirl, 2, (int)c.preset);
                float ringZ1 = curLen * (0.64f - 0.14f * ease);
                float ringR1 = curRad * (0.52f + 0.36f * ease);
                MSC_DrawMachCollar(Vector3Add(apex, Vector3Scale(d, ringZ1)), d, right, up,
                                   ringR1 * 0.56f, ringR1 * 1.24f, curLen * 0.26f, phase * 0.8f, 0.90f);

                float ringZ2 = curLen * (0.30f - 0.16f * ease);
                float ringR2 = curRad * (0.74f + 0.48f * ease);
                MSC_DrawMachCollar(Vector3Add(apex, Vector3Scale(d, ringZ2)), d, right, up,
                                   ringR2 * 0.62f, ringR2 * 1.28f, curLen * 0.32f, -phase * 1.1f + 2.3f, 0.74f);
                rlDrawRenderBatchActive();
            }

            // Layer 3: Directional kinetic qi streaks / velocity needles
            if (c.showStreaks) {
                MSC_SetUniforms(m, passOpacity * 0.85f, emissionGain * 1.25f, t01, fSeed + 19.3f, premul, c.swirl, 3, (int)c.preset);
                MSC_DrawKineticStreaks(apex, d, right, up, curLen, curRad, t01, seed, 0.95f);
                rlDrawRenderBatchActive();
            }

            SkillManager_EndShader();
        } else {
            // Minimal fallback if shader failed to compile
            rlSetTexture(0);
            MSC_DrawSculptedShell(apex, d, right, up, curLen, curRad,
                                  18, 6, false, 0.0f, 0.0f, 0.5f);
            rlDrawRenderBatchActive();
        }

        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeMartialShockCone(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                                 float length, float maxRadius, float t01)
{
    VFX_MartialShockConeConfig cfg = VFX_MartialShockCone_DefaultConfig();
    cfg.material = mat;
    cfg.length = length;
    cfg.maxRadius = maxRadius;
    if (mat == VC_MAT_EARTH) cfg.preset = VFX_SHOCKCONE_CONCUSSIVE_BREAKER;
    else if (mat == VC_MAT_FIRE || mat == VC_MAT_LIGHTNING || mat == VC_MAT_VOID) cfg.preset = VFX_SHOCKCONE_QI_VORTEX;
    else cfg.preset = VFX_SHOCKCONE_MACH_PUNCH;

    unsigned int seed = (unsigned int)(fabsf(origin.x * 131.0f + origin.y * 53.0f + origin.z * 257.0f)) + 17u;
    VFX_ComposeMartialShockConeEx(origin, dir, t01, &cfg, seed);
}

int VFX_MartialShockCone_SpawnEx(Vector3 origin, Vector3 dir,
                                 const VFX_MartialShockConeConfig *cfg, float duration)
{
    int slot = -1;
    for (int i = 0; i < VC_SHOCKCONE_MAX; i++) {
        if (!s_shockCones[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;

    Vector3 d = (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 0.0f, 1.0f };
    VFX_MartialShockConeConfig c = cfg ? *cfg : VFX_MartialShockCone_DefaultConfig();
    if (c.length < 0.2f) c.length = 2.2f;
    if (c.maxRadius < 0.1f) c.maxRadius = 0.85f;

    VC_MartialShockConeInst *inst = &s_shockCones[slot];
    inst->active   = true;
    inst->origin   = origin;
    inst->dir      = d;
    inst->cfg      = c;
    inst->elapsed  = 0.0f;
    inst->duration = (duration > 0.06f) ? duration : 0.28f;
    inst->seed     = ++s_shockConeSeedSalt * 2654435761u;

    ScreenDistort_Add(Vector3Add(origin, Vector3Scale(d, c.length * 0.45f)),
                      c.maxRadius * 1.45f, 0.038f, inst->duration * 0.82f, 1.9f);
    return slot + 1;
}

int VFX_MartialShockCone_Spawn(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                               float length, float maxRadius, float duration)
{
    VFX_MartialShockConeConfig cfg = VFX_MartialShockCone_DefaultConfig();
    cfg.material  = mat;
    cfg.length    = (length > 0.2f) ? length : 2.2f;
    cfg.maxRadius = (maxRadius > 0.1f) ? maxRadius : 0.85f;
    if (mat == VC_MAT_EARTH) {
        cfg.preset = VFX_SHOCKCONE_CONCUSSIVE_BREAKER;
        cfg.swirl = 0.65f;
    } else if (mat == VC_MAT_FIRE || mat == VC_MAT_LIGHTNING || mat == VC_MAT_VOID) {
        cfg.preset = VFX_SHOCKCONE_QI_VORTEX;
        cfg.swirl = 1.3f;
    } else {
        cfg.preset = VFX_SHOCKCONE_MACH_PUNCH;
        cfg.swirl = 1.0f;
    }
    return VFX_MartialShockCone_SpawnEx(origin, dir, &cfg, duration);
}

static void VC_MartialShockCone_Update(float dt)
{
    for (int i = 0; i < VC_SHOCKCONE_MAX; i++) {
        if (!s_shockCones[i].active) continue;
        s_shockCones[i].elapsed += dt;
        if (s_shockCones[i].elapsed >= s_shockCones[i].duration) {
            s_shockCones[i].active = false;
        }
    }
}

static void VC_MartialShockCone_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < VC_SHOCKCONE_MAX; i++) {
        const VC_MartialShockConeInst *inst = &s_shockCones[i];
        if (!inst->active) continue;
        float t01 = Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f);
        VFX_ComposeMartialShockConeEx(inst->origin, inst->dir, t01, &inst->cfg, inst->seed);
    }
}
