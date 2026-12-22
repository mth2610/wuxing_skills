// ── vc_ground_pulse.inl ──────────────────────────────────────────────────────
// Unified WebGL2 GroundPulseFX (Primary VFX 09):
//   0 = VFX_GROUND_PULSE_WATER (Thủy chấn): caustic ground disc + 9 ripple bands
//       (3 rows x 3 styles with 37ms lag) + 174 velocity-aligned splash slivers.
//   1 = VFX_GROUND_PULSE_EARTH (Địa liệt): baked radial fracture cracks + 6 dust
//       and magma shock bands + 148 spinning stone flakes & embers.
// Reuses Shockwave_GetNoiseTex() (shared 512x512 periodic RGBA noise).
// Single-sampler per draw via texture0 (zero multi-sampler hazard under rlvk).

#define GP_MARKS_SIZE 512
#define GP_POOL_MAX   12
#define GP_DISC_SEGS  64
#define GP_BAND_SEGS  128

typedef struct {
    int preset;
    Vector3 primary, highlight, accent, shadow, carrier;
} GP_Palette;

static const GP_Palette k_gpPalettes[VFX_GROUND_PULSE_PRESET_COUNT] = {
    [VFX_GROUND_PULSE_WATER] = {
        0,
        {0.055f, 0.960f, 0.850f}, {0.970f, 1.590f, 1.710f},
        {0.055f, 0.960f, 0.850f}, {0.014f, 0.290f, 0.380f},
        {0.040f, 0.360f, 0.420f}
    },
    [VFX_GROUND_PULSE_EARTH] = {
        1,
        {1.800f, 0.520f, 0.049f}, {1.920f, 1.140f, 0.340f},
        {1.700f, 0.171f, 0.018f}, {0.540f, 0.042f, 0.005f},
        {0.420f, 0.110f, 0.030f}
    }
};

static const char *const k_gpPresetNames[VFX_GROUND_PULSE_PRESET_COUNT] = {
    "THUY CHAN (WATER)",
    "DIA LIET (EARTH)"
};

static const char *const k_gpMatNames[VC_MAT_COUNT + 1] = {
    [VC_MAT_FIRE] = "FIRE", [VC_MAT_ICE] = "ICE", [VC_MAT_WATER] = "WATER",
    [VC_MAT_LIGHTNING] = "LIGHTNING", [VC_MAT_EARTH] = "EARTH", [VC_MAT_WOOD] = "WOOD",
    [VC_MAT_METAL] = "METAL", [VC_MAT_TAIJI] = "TAIJI", [VC_MAT_HOLY] = "HOLY",
    [VC_MAT_VOID] = "VOID", [VC_MAT_POISON] = "POISON", [VC_MAT_QI] = "QI",
    [VC_MAT_COUNT] = "PRESET"
};

typedef struct {
    Shader shader;
    int layer, preset;
    int clock, wave;
    int primary, highlight, accent, shadow, carrier;
} GP_Shader;

static GP_Shader s_gpShader = {0};
static bool      s_gpShaderTried = false;
static Texture2D s_gpMarksTex = {0};
static bool      s_gpMarksTried = false;
static unsigned char s_gpMarksBytes[GP_MARKS_SIZE * GP_MARKS_SIZE * 4];

static VFX_GroundPulseConfig s_gpLiveCfg;
static bool s_gpLiveInit = false;

typedef struct {
    bool active;
    Vector3 center;
    VFX_GroundPulseConfig cfg;
    float elapsed, duration;
} GP_Slot;

static GP_Slot s_gpPool[GP_POOL_MAX];

static float GP_Rand(unsigned int *state)
{
    *state = (*state) * 1664525u + 1013904223u;
    return (float)(*state) * (1.0f / 4294967296.0f);
}

static float GP_Ripple(float a, float age)
{
    return 0.034f * sinf(9.0f * a + 7.0f * age) +
           0.019f * sinf(23.0f * a + 17.0f * age) +
           0.011f * sinf(55.0f * a + 3.0f * age);
}

static float GP_Ease(float u)
{
    float s = Shockwave_Clamp01(u);
    float inv = 1.0f - s;
    return 1.0f - inv * inv * inv;
}

static void GP_RasterLine(float x0, float y0, float x1, float y1, float halfW,
                          int channel, unsigned char intensity, bool additive)
{
    const float S = (float)GP_MARKS_SIZE;
    float px0 = (x0 * 0.5f + 0.5f) * S;
    float py0 = (y0 * 0.5f + 0.5f) * S;
    float px1 = (x1 * 0.5f + 0.5f) * S;
    float py1 = (y1 * 0.5f + 0.5f) * S;
    float rPx = fmaxf(0.65f, halfW * 0.5f * S);
    int minX = (int)fmaxf(0.0f, floorf(fminf(px0, px1) - rPx - 1.0f));
    int maxX = (int)fminf(S - 1.0f, ceilf(fmaxf(px0, px1) + rPx + 1.0f));
    int minY = (int)fmaxf(0.0f, floorf(fminf(py0, py1) - rPx - 1.0f));
    int maxY = (int)fminf(S - 1.0f, ceilf(fmaxf(py0, py1) + rPx + 1.0f));
    float dx = px1 - px0, dy = py1 - py0;
    float lenSq = dx * dx + dy * dy;
    float invLenSq = lenSq > 1e-6f ? 1.0f / lenSq : 0.0f;

    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            float t = lenSq > 1e-6f ? Shockwave_Clamp01(((x + 0.5f - px0) * dx + (y + 0.5f - py0) * dy) * invLenSq) : 0.0f;
            float cx = px0 + dx * t - (x + 0.5f);
            float cy = py0 + dy * t - (y + 0.5f);
            float dist = sqrtf(cx * cx + cy * cy);
            if (dist >= rPx + 1.0f) continue;
            float cov = 1.0f - Shockwave_Smooth01((dist - fmaxf(0.0f, rPx - 0.6f)) / 1.1f);
            int idx = (y * GP_MARKS_SIZE + x) * 4 + channel;
            int val = (int)((float)intensity * cov);
            if (additive) {
                int sum = (int)s_gpMarksBytes[idx] + val;
                s_gpMarksBytes[idx] = (unsigned char)(sum > 255 ? 255 : sum);
            } else if (val > s_gpMarksBytes[idx]) {
                s_gpMarksBytes[idx] = (unsigned char)val;
            }
        }
    }
}

static void GP_RasterTri(float ax, float ay, float bx, float by, float cx, float cy,
                         int channel, unsigned char intensity)
{
    const float S = (float)GP_MARKS_SIZE;
    float p0x = (ax * 0.5f + 0.5f) * S, p0y = (ay * 0.5f + 0.5f) * S;
    float p1x = (bx * 0.5f + 0.5f) * S, p1y = (by * 0.5f + 0.5f) * S;
    float p2x = (cx * 0.5f + 0.5f) * S, p2y = (cy * 0.5f + 0.5f) * S;
    int minX = (int)fmaxf(0.0f, floorf(fminf(p0x, fminf(p1x, p2x))));
    int maxX = (int)fminf(S - 1.0f, ceilf(fmaxf(p0x, fmaxf(p1x, p2x))));
    int minY = (int)fmaxf(0.0f, floorf(fminf(p0y, fminf(p1y, p2y))));
    int maxY = (int)fminf(S - 1.0f, ceilf(fmaxf(p0y, fmaxf(p1y, p2y))));
    float area = (p1x - p0x) * (p2y - p0y) - (p2x - p0x) * (p1y - p0y);
    if (fabsf(area) < 1e-4f) return;
    float invA = 1.0f / area;

    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((p1x - px) * (p2y - py) - (p2x - px) * (p1y - py)) * invA;
            float w1 = ((p2x - px) * (p0y - py) - (p0x - px) * (p2y - py)) * invA;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
            int idx = (y * GP_MARKS_SIZE + x) * 4 + channel;
            int sum = (int)s_gpMarksBytes[idx] + (int)intensity;
            s_gpMarksBytes[idx] = (unsigned char)(sum > 255 ? 255 : sum);
        }
    }
}

typedef struct { float x, y; } GP_Pt;

static void GP_SplitSegment(unsigned int *rng, GP_Pt a, GP_Pt b, float amount, int steps,
                            GP_Pt *out, int *count, int maxOut)
{
    if (steps <= 0 || *count >= maxOut) {
        if (*count < maxOut) out[(*count)++] = b;
        return;
    }
    float off = (GP_Rand(rng) - 0.5f) * amount;
    GP_Pt mid = {
        0.5f * (a.x + b.x) + (b.y - a.y) * off,
        0.5f * (a.y + b.y) - (b.x - a.x) * off
    };
    GP_SplitSegment(rng, a, mid, amount * 0.88f, steps - 1, out, count, maxOut);
    GP_SplitSegment(rng, mid, b, amount * 0.88f, steps - 1, out, count, maxOut);
}

static void GP_AddCrack(unsigned int *rng, GP_Pt p, float a, float len, float w, int level,
                        GP_Pt *rootPts, int *rootLen, int maxRootPts)
{
    static GP_Pt run[96];
    int n = 0;
    run[n++] = p;
    GP_Pt end = { p.x + len * cosf(a), p.y + len * sinf(a) };
    int steps = level == 2 ? 6 : (level == 1 ? 4 : 3);
    GP_SplitSegment(rng, p, end, level == 2 ? 0.69f : 0.79f, steps, run, &n, 96);

    if (rootPts && rootLen) {
        int cp = n < maxRootPts ? n : maxRootPts;
        for (int i = 0; i < cp; ++i) rootPts[i] = run[i];
        *rootLen = cp;
    }

    unsigned char veinR = level == 2 ? 223 : (level == 1 ? 184 : 120);
    for (int i = 1; i < n; ++i) {
        GP_Pt p0 = run[i - 1], p1 = run[i];
        float f = 1.0f - (float)(i - 1) / (float)fmaxf(1.0f, (float)(n - 1));
        float kw = fmaxf(0.0018f, w * (0.64f + 0.65f * GP_Rand(rng)) * (0.092f + 0.908f * f));
        GP_RasterLine(p0.x, p0.y, p1.x, p1.y, kw * 0.85f, 0, veinR, true);
        if (GP_Rand(rng) <= 0.27f) {
            float sc = (GP_Rand(rng) > 0.5f ? -1.0f : 1.0f) * (0.5f + 1.95f * GP_Rand(rng));
            float tipX = p1.x + (p1.y - p0.y) * sc;
            float tipY = p1.y - (p1.x - p0.x) * sc;
            unsigned char fg = (unsigned char)((0.06f + 0.45f * GP_Rand(rng)) * 255.0f);
            GP_RasterTri(p0.x, p0.y, p1.x, p1.y, tipX, tipY, 1, fg);
            if (level > 0 && GP_Rand(rng) > 0.76f)
                GP_RasterLine(p1.x, p1.y, tipX, tipY, 0.0016f, 1, 128, false);
        }
    }

    if (level > 0) {
        float side = GP_Rand(rng) < 0.5f ? 1.0f : -1.0f;
        float stepMin = level == 2 ? 0.083f : 0.223f;
        float stepRnd = level == 2 ? 0.133f : 0.17f;
        for (float u = 0.13f + GP_Rand(rng) * 0.11f; u < 0.87f; u += stepMin + stepRnd * GP_Rand(rng)) {
            int idx = (int)(u * (float)(n - 1));
            if (idx >= n) idx = n - 1;
            float ang = a + side * (0.49f + 0.90f * GP_Rand(rng));
            float span = len * (0.119f + (1.0f - u) * 0.37f * GP_Rand(rng));
            float nw = w * (0.29f + 0.25f * GP_Rand(rng)) * (1.0f - u * 0.43f);
            GP_AddCrack(rng, run[idx], ang, span, nw, level - 1, NULL, NULL, 0);
            side = -side;
        }
    }
}

static void GP_InitMarksTex(void)
{
    if (s_gpMarksTried) return;
    s_gpMarksTried = true;

    for (int i = 0; i < GP_MARKS_SIZE * GP_MARKS_SIZE * 4; ++i) s_gpMarksBytes[i] = 0;

    static GP_Pt roots[13][96];
    static int rootLens[13];
    unsigned int rng = 893157u;
    for (int i = 0; i < 13; ++i) {
        float a = ((float)i + 0.54f * GP_Rand(&rng)) * TAU / 13.0f;
        float r = (i % 3 == 0) ? 0.95f : (0.61f + 0.27f * GP_Rand(&rng));
        float w = 0.010f + 0.012f * GP_Rand(&rng);
        GP_AddCrack(&rng, (GP_Pt){0.0f, 0.0f}, a, r, w, 2, roots[i], &rootLens[i], 96);
    }
    for (int i = 0; i < 13; ++i) {
        int next = (i + 1) % 13;
        for (int j = 0; j < 3; ++j) {
            if (j == 2 && GP_Rand(&rng) < 0.46f) continue;
            int k0 = 8 + j * 12 + (int)(GP_Rand(&rng) * 8.0f);
            int k1 = 8 + j * 12 + (int)(GP_Rand(&rng) * 10.0f);
            if (k0 >= rootLens[i]) k0 = rootLens[i] - 1;
            if (k1 >= rootLens[next]) k1 = rootLens[next] - 1;
            if (k0 < 0 || k1 < 0) continue;
            GP_Pt p0 = roots[i][k0], p1 = roots[next][k1];
            static GP_Pt crossRun[32];
            int cn = 0;
            crossRun[cn++] = p0;
            GP_SplitSegment(&rng, p0, p1, 0.70f, 4, crossRun, &cn, 32);
            float w = 0.002f + 0.005f * GP_Rand(&rng);
            for (int m = 1; m < cn; ++m)
                GP_RasterLine(crossRun[m - 1].x, crossRun[m - 1].y, crossRun[m].x, crossRun[m].y, w, 0, 120, true);
        }
    }

    Image img = {
        .data = s_gpMarksBytes,
        .width = GP_MARKS_SIZE,
        .height = GP_MARKS_SIZE,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
    };
    s_gpMarksTex = LoadTextureFromImage(img);
    if (s_gpMarksTex.id != 0) {
        GenTextureMipmaps(&s_gpMarksTex);
        SetTextureWrap(s_gpMarksTex, TEXTURE_WRAP_CLAMP);
        SetTextureFilter(s_gpMarksTex, TEXTURE_FILTER_TRILINEAR);
    }
}

static void GP_InitShader(void)
{
    if (s_gpShaderTried) return;
    s_gpShaderTried = true;
    GP_InitMarksTex();
    Shader sh = ResourceManager_LoadShader("core/shaders/ground_pulse.vs",
                                           "core/shaders/ground_pulse.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return;
    s_gpShader = (GP_Shader){
        .shader    = sh,
        .layer     = GetShaderLocation(sh, "u_layer"),
        .preset    = GetShaderLocation(sh, "u_preset"),
        .clock     = GetShaderLocation(sh, "u_clock"),
        .wave      = GetShaderLocation(sh, "u_wave"),
        .primary   = GetShaderLocation(sh, "u_primary"),
        .highlight = GetShaderLocation(sh, "u_highlight"),
        .accent    = GetShaderLocation(sh, "u_accent"),
        .shadow    = GetShaderLocation(sh, "u_shadow"),
        .carrier   = GetShaderLocation(sh, "u_carrier")
    };
}

static GP_Palette GP_GetPalette(VFX_GroundPulsePreset preset, VC_MaterialId mat)
{
    GP_Palette p = k_gpPalettes[(unsigned int)preset < VFX_GROUND_PULSE_PRESET_COUNT ? preset : 0];
    if ((unsigned int)mat < VC_MAT_COUNT) {
        const VFX_ElementMaterial *m = VFX_Material(mat);
        Vector4 b4 = ColorNormalize(m->body);
        Vector4 g4 = ColorNormalize(m->glow);
        Vector3 b = {b4.x, b4.y, b4.z};
        Vector3 g = {g4.x, g4.y, g4.z};
        p.primary = Vector3Scale(g, p.preset == 0 ? 1.15f : 1.45f);
        p.highlight = Vector3Scale(Vector3Lerp(g, (Vector3){1.0f, 1.0f, 1.0f}, 0.56f), 1.65f);
        p.accent = Vector3Scale(g, 1.35f);
        p.shadow = Vector3Scale(b, 0.58f);
        p.carrier = (Vector3){
            Clamp(b.x * 0.58f, 0.0f, 1.0f),
            Clamp(b.y * 0.58f, 0.0f, 1.0f),
            Clamp(b.z * 0.58f, 0.0f, 1.0f)
        };
    }
    return p;
}

static VFX_GroundPulsePreset GP_ValidPreset(VFX_GroundPulsePreset p)
{
    return (unsigned int)p < VFX_GROUND_PULSE_PRESET_COUNT ? p : VFX_GROUND_PULSE_WATER;
}

const char *VFX_GroundPulsePreset_Name(VFX_GroundPulsePreset preset)
{
    return k_gpPresetNames[GP_ValidPreset(preset)];
}

static float GP_DefaultDuration(VFX_GroundPulsePreset preset)
{
    return preset == VFX_GROUND_PULSE_EARTH ? 1.28f : 0.88f;
}

VFX_GroundPulseConfig VFX_GroundPulse_DefaultConfig(VFX_GroundPulsePreset preset)
{
    VFX_GroundPulsePreset p = GP_ValidPreset(preset);
    return (VFX_GroundPulseConfig){
        .preset = p,
        .material = VC_MAT_COUNT,
        .radius = 5.82f,
        .duration = GP_DefaultDuration(p),
        .intensity = 1.0f,
        .bloomBoost = 1.2f,
        .hideDetails = false,
        .seed = 0u
    };
}

void VFX_GroundPulse_ApplyPreset(VFX_GroundPulseConfig *cfg, VFX_GroundPulsePreset preset)
{
    if (cfg) *cfg = VFX_GroundPulse_DefaultConfig(preset);
}

VFX_GroundPulseConfig *VFX_GroundPulse_GetLiveConfig(void)
{
    if (!s_gpLiveInit) {
        s_gpLiveCfg = VFX_GroundPulse_DefaultConfig(VFX_GROUND_PULSE_WATER);
        s_gpLiveInit = true;
    }
    return &s_gpLiveCfg;
}

int VFX_GroundPulse_GetParams(VFX_GroundPulseConfig *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Ground Pulse", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->preset, .enumNames = k_gpPresetNames,
        .enumCount = VFX_GROUND_PULSE_PRESET_COUNT,
        .minInt = 0, .maxInt = VFX_GROUND_PULSE_PRESET_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Material", .group = "Ground Pulse", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->material, .enumNames = k_gpMatNames,
        .enumCount = VC_MAT_COUNT + 1,
        .minInt = 0, .maxInt = VC_MAT_COUNT, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Radius", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->radius, .minFloat = 1.0f, .maxFloat = 12.0f, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->intensity, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Bloom Boost", .group = "Style", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->bloomBoost, .minFloat = 0.2f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Hide Details", .group = "Layers", .type = VFX_PARAM_BOOL,
        .valPtr = &cfg->hideDetails
    };
    return n;
}

static float GP_GroundY(Vector3 center, float wx, float wz, float conform)
{
    if (conform <= 0.0f) return center.y;
    float g = VFX_GroundHeightFromMap(wx, wz, NULL);
    return (isfinite(g) && g >= -1000.0f) ? (center.y + (g - center.y) * conform) : center.y;
}

static void GP_EmitSetUniforms(float age, float q, float R, float gain,
                               float lead, float env, float bloom, const GP_Palette *pal)
{
    float clockV[4] = {age, q, R, gain};
    float waveV[4]  = {lead, env, bloom, 0.0f};
    if (s_gpShader.clock >= 0)     SetShaderValue(s_gpShader.shader, s_gpShader.clock, clockV, SHADER_UNIFORM_VEC4);
    if (s_gpShader.wave >= 0)      SetShaderValue(s_gpShader.shader, s_gpShader.wave, waveV, SHADER_UNIFORM_VEC4);
    if (s_gpShader.primary >= 0)   SetShaderValue(s_gpShader.shader, s_gpShader.primary, &pal->primary, SHADER_UNIFORM_VEC3);
    if (s_gpShader.highlight >= 0) SetShaderValue(s_gpShader.shader, s_gpShader.highlight, &pal->highlight, SHADER_UNIFORM_VEC3);
    if (s_gpShader.accent >= 0)    SetShaderValue(s_gpShader.shader, s_gpShader.accent, &pal->accent, SHADER_UNIFORM_VEC3);
    if (s_gpShader.shadow >= 0)    SetShaderValue(s_gpShader.shader, s_gpShader.shadow, &pal->shadow, SHADER_UNIFORM_VEC3);
    if (s_gpShader.carrier >= 0)   SetShaderValue(s_gpShader.shader, s_gpShader.carrier, &pal->carrier, SHADER_UNIFORM_VEC3);
}

void VFX_ComposeGroundPulseEx(Vector3 center, float t01, const VFX_GroundPulseConfig *cfgIn)
{
    if (!(t01 > 0.0f && t01 < 1.0f)) return;
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return;
    VFX_GroundPulseConfig cfg = cfgIn ? *cfgIn : VFX_GroundPulse_DefaultConfig(VFX_GROUND_PULSE_WATER);
    VFX_GroundPulsePreset preset = GP_ValidPreset(cfg.preset);
    int pi = (int)preset;
    float R = (isfinite(cfg.radius) && cfg.radius > 0.1f) ? cfg.radius : 5.82f;
    float dur = (isfinite(cfg.duration) && cfg.duration > 0.05f) ? cfg.duration : GP_DefaultDuration(preset);
    float q = Clamp(t01, 0.001f, 0.999f);
    float age = q * dur;
    float lead = (preset == VFX_GROUND_PULSE_WATER)
               ? (1.0f - expf(-3.9f * age))
               : GP_Ease(q * 1.34f);
    float env = Shockwave_Smooth01(q / 0.05f) *
                (1.0f - Shockwave_Smooth01((q - (preset == VFX_GROUND_PULSE_EARTH ? 0.51f : 0.405f)) /
                                           (preset == VFX_GROUND_PULSE_EARTH ? 0.49f : 0.595f)));
    float gain = (isfinite(cfg.intensity) && cfg.intensity > 0.0f ? cfg.intensity : 1.0f) *
                 (preset == VFX_GROUND_PULSE_EARTH ? 0.98f : 1.03f);
    float bloom = (isfinite(cfg.bloomBoost) && cfg.bloomBoost > 0.0f) ? cfg.bloomBoost : 1.2f;
    if (env * gain < 0.001f) return;

    GP_InitShader();
    Texture2D noiseTex = Shockwave_GetNoiseTex();
    if (s_gpShader.shader.id == 0 || noiseTex.id == 0) return;
    if (preset == VFX_GROUND_PULSE_EARTH && s_gpMarksTex.id == 0) return;

    GP_Palette pal = GP_GetPalette(preset, cfg.material);
    float groundC = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    float conform = (isfinite(groundC) && groundC >= -1000.0f && fabsf(center.y - groundC) < 0.9f) ? 1.0f : 0.0f;
    float lift = 0.032f + 0.002f * R;

    int quality = GfxQuality_Get();
    int bandSegs = quality >= GFX_HIGH ? GP_BAND_SEGS : (quality >= GFX_MED ? 96 : 64);
    int bands = preset == VFX_GROUND_PULSE_WATER ? 9 : 6;
    int bitCount = preset == VFX_GROUND_PULSE_WATER ? 174 : 148;
    if (quality < GFX_HIGH) bitCount = (bitCount * 2) / 3;

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDisableBackfaceCulling();
    SkillManager_BeginShader(s_gpShader.shader);
    GP_EmitSetUniforms(age, q, R, gain, lead, env, bloom, &pal);
    if (s_gpShader.preset >= 0) SetShaderValue(s_gpShader.shader, s_gpShader.preset, &pi, SHADER_UNIFORM_INT);

    // Layer 0: Ground disc (marks texture for Earth fracture, shared noise for Water).
    {
        int layer0 = 0;
        if (s_gpShader.layer >= 0) SetShaderValue(s_gpShader.shader, s_gpShader.layer, &layer0, SHADER_UNIFORM_INT);
    }
    rlSetTexture(preset == VFX_GROUND_PULSE_EARTH ? s_gpMarksTex.id : noiseTex.id);
    rlBegin(RL_TRIANGLES);
    {
        float reach = preset == VFX_GROUND_PULSE_EARTH ? fminf(1.035f, lead * 1.19f + 0.012f) : (lead * 1.095f);
        Vector3 cPos = {center.x, GP_GroundY(center, center.x, center.z, conform) + lift, center.z};
        rlColor4ub(0, 0, 0, 255);
        rlNormal3f(1.0f, 0.0f, 0.0f);
        for (int i = 0; i < GP_DISC_SEGS; ++i) {
            rlCheckRenderBatchLimit(3);
            float a0 = TAU * (float)i / (float)GP_DISC_SEGS;
            float a1 = TAU * (float)(i + 1) / (float)GP_DISC_SEGS;
            float px0 = cosf(a0) * reach, pz0 = sinf(a0) * reach;
            float px1 = cosf(a1) * reach, pz1 = sinf(a1) * reach;
            float wx0 = center.x + R * px0, wz0 = center.z + R * pz0;
            float wx1 = center.x + R * px1, wz1 = center.z + R * pz1;
            rlTexCoord2f(0.0f, 0.0f); rlVertex3f(cPos.x, cPos.y, cPos.z);
            rlTexCoord2f(px0, pz0);   rlVertex3f(wx0, GP_GroundY(center, wx0, wz0, conform) + lift, wz0);
            rlTexCoord2f(px1, pz1);   rlVertex3f(wx1, GP_GroundY(center, wx1, wz1, conform) + lift, wz1);
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();

    // Layer 1: Concentric billowing ripple / dust bands (shared noise texture).
    {
        int layer1 = 1;
        if (s_gpShader.layer >= 0) SetShaderValue(s_gpShader.shader, s_gpShader.layer, &layer1, SHADER_UNIFORM_INT);
    }
    rlSetTexture(noiseTex.id);
    rlBegin(RL_QUADS);
    for (int id = 0; id < bands; ++id) {
        float fi = (float)id;
        float row = floorf(fi / 3.0f);
        float style = fi - row * 3.0f;
        float bandAge = fmaxf(0.0f, age - row * 0.037f);
        float lifeW = 1.0f - expf(-3.9f * bandAge);
        float delayE = floorf(fi * 0.5f) * 0.071f;
        float lifeE = GP_Ease((q - delayE) * 1.34f);
        float weight = preset == VFX_GROUND_PULSE_WATER
                     ? (Shockwave_Smooth01(bandAge / 0.035f) * (1.0f - 0.22f * row))
                     : (Shockwave_Smooth01((q - delayE) / 0.052f) * (1.0f - 0.126f * fi));
        if (weight <= 0.002f) continue;
        unsigned char cW = (unsigned char)(Clamp(weight, 0.0f, 1.0f) * 255.0f + 0.5f);
        unsigned char cStyle = (unsigned char)(style + 0.5f);
        Vector3 prevB = {0}, prevT = {0};
        float prevS = 0.0f, prevN = 0.0f;
        for (int i = 0; i <= bandSegs; ++i) {
            float s = (float)i / (float)bandSegs;
            float a = s * TAU;
            float ca = cosf(a), sa = sinf(a);
            float n, r0, r1, y0, y1;
            if (preset == VFX_GROUND_PULSE_WATER) {
                n = GP_Ripple(a, bandAge);
                float w = style < 0.5f ? 0.077f : (style < 1.5f ? 0.011f : 0.039f);
                float ctr = lifeW * (1.0f - 0.091f * row + 0.35f * n);
                float shift = style > 1.5f ? 0.041f : 0.0f;
                r0 = ctr + (-w - shift) * (0.05f + lifeW);
                r1 = ctr + ( w - shift) * (0.05f + lifeW);
                y0 = lift + R * lifeW * (0.009f + 0.17f * n);
                y1 = y0 + (style > 1.5f ? R * lifeW * 0.032f : 0.0f);
            } else {
                n = GP_Ripple(a, age + fi * 0.63f) * 0.61f + 0.006f * sinf(41.0f * a - 3.0f * age);
                float w = ((id & 1) == 0 ? 0.099f : 0.014f) * lifeE;
                float ctr = lifeE * (0.955f - 0.046f * fi + 0.94f * n);
                r0 = ctr - w;
                r1 = ctr + w;
                y0 = lift + R * lifeE * (0.014f + 0.13f * n - 0.001f);
                y1 = lift + R * lifeE * (0.014f + 0.13f * n + 0.001f);
            }
            float bx = center.x + R * ca * r0, bz = center.z + R * sa * r0;
            float tx = center.x + R * ca * r1, tz = center.z + R * sa * r1;
            Vector3 pB = {bx, GP_GroundY(center, bx, bz, conform) + y0, bz};
            Vector3 pT = {tx, GP_GroundY(center, tx, tz, conform) + y1, tz};
            if (i > 0) {
                rlCheckRenderBatchLimit(4);
                rlColor4ub((unsigned char)id, cStyle, 0, cW);
                rlNormal3f(1.0f + prevN, 0.0f, 0.0f);
                rlTexCoord2f(prevS, -1.0f); rlVertex3f(prevB.x, prevB.y, prevB.z);
                rlNormal3f(1.0f + n, 0.0f, 0.0f);
                rlTexCoord2f(s,     -1.0f); rlVertex3f(pB.x, pB.y, pB.z);
                rlNormal3f(1.0f + n, 0.0f, 0.0f);
                rlTexCoord2f(s,      1.0f); rlVertex3f(pT.x, pT.y, pT.z);
                rlNormal3f(1.0f + prevN, 0.0f, 0.0f);
                rlTexCoord2f(prevS,  1.0f); rlVertex3f(prevT.x, prevT.y, prevT.z);
            }
            prevB = pB; prevT = pT; prevS = s; prevN = n;
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();

    // Layer 2: Velocity-aligned water slivers / spinning stone flakes & embers.
    if (!cfg.hideDetails) {
        int layer2 = 2;
        if (s_gpShader.layer >= 0) SetShaderValue(s_gpShader.shader, s_gpShader.layer, &layer2, SHADER_UNIFORM_INT);
        Vector3 camFwd = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
        Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camFwd, camera.up));
        Vector3 camUp = Vector3CrossProduct(camRight, camFwd);
        float fovyRad = Clamp(camera.fovy, 10.0f, 120.0f) * (PI / 180.0f);
        float viewH = fmaxf((float)GetRenderHeight(), 1.0f);

        rlSetTexture(0);
        rlBegin(RL_QUADS);
        for (int i = 0; i < bitCount; ++i) {
            float id = (float)i;
            float u = Shockwave_SeedHash(id + 18.714f);
            float v = Shockwave_SeedHash(id + 32.7f);
            float z = Shockwave_SeedHash(id + 0.52f);
            float k = Shockwave_SeedHash(id + 6.17f);
            float birth = 0.058f + 0.46f * u;
            float x = Shockwave_Clamp01((q - birth) / (0.126f + 0.299f * v));
            float fade = Shockwave_Smooth01(x / 0.036f) * (1.0f - Shockwave_Smooth01((x - 0.38f) / 0.62f));
            if (fade <= 0.005f) continue;

            float a = id * 2.39996323f;
            float dx = cosf(a), dz = sinf(a);
            float arc = 4.0f * x * (1.0f - x);
            float r, high, w, span;
            Vector3 axX, axY;
            if (preset == VFX_GROUND_PULSE_WATER) {
                r = (1.0f - expf(-3.9f * birth * 0.88f)) * (0.93f + 0.14f * k) + (0.13f + 0.17f * k) * x;
                high = 0.008f + (0.029f + 0.134f * z * z) * arc;
                w = 0.0024f + 0.0067f * v * v;
                span = w * (1.0f + fabsf(1.0f - 2.0f * x) * 2.67f);
            } else {
                r = GP_Ease(1.34f * birth) * (0.63f + 0.34f * k) + x * (0.077f + 0.24f * z * z);
                high = 0.007f + (0.045f + 0.19f * v * v) * arc;
                w = 0.002f + 0.011f * k * k;
                span = w * (0.91f + 0.83f * z);
            }

            float wx = center.x + R * r * dx;
            float wz = center.z + R * r * dz;
            Vector3 wp = { wx, GP_GroundY(center, wx, wz, conform) + lift + R * high, wz };
            float dist = fmaxf(Vector3DotProduct(Vector3Subtract(wp, camera.position), camFwd), 0.1f);
            float pxWorld = (2.0f * dist * tanf(fovyRad * 0.5f)) / viewH;
            float wWorld = fmaxf(R * w, pxWorld * 0.9f);
            float lWorld = fmaxf(R * span, pxWorld * 0.9f);
            float pxFade = fminf(1.0f, (R * w) / fmaxf(pxWorld * 0.9f, 1e-5f));
            float wt = fade * pxFade;
            if (wt <= 0.005f) continue;

            if (preset == VFX_GROUND_PULSE_WATER) {
                float up = (1.0f - 2.0f * x) * (0.61f + 1.32f * z);
                Vector3 tanW = { dx, up, dz };
                float tx = Vector3DotProduct(tanW, camRight);
                float ty = Vector3DotProduct(tanW, camUp);
                float tLen = sqrtf(tx * tx + ty * ty);
                if (tLen > 1e-4f) { tx /= tLen; ty /= tLen; } else { tx = 1.0f; ty = 0.0f; }
                axX = Vector3Add(Vector3Scale(camRight, tx), Vector3Scale(camUp, ty));
                axY = Vector3Add(Vector3Scale(camRight, -ty), Vector3Scale(camUp, tx));
            } else {
                float ang = k * TAU + x * (2.0f + 4.0f * k);
                float ca = cosf(ang), sa = sinf(ang);
                axX = Vector3Add(Vector3Scale(camRight, ca), Vector3Scale(camUp, sa));
                axY = Vector3Add(Vector3Scale(camRight, -sa), Vector3Scale(camUp, ca));
            }

            Vector3 p0 = Vector3Add(wp, Vector3Add(Vector3Scale(axX, -lWorld), Vector3Scale(axY, -wWorld)));
            Vector3 p1 = Vector3Add(wp, Vector3Add(Vector3Scale(axX,  lWorld), Vector3Scale(axY, -wWorld)));
            Vector3 p2 = Vector3Add(wp, Vector3Add(Vector3Scale(axX,  lWorld), Vector3Scale(axY,  wWorld)));
            Vector3 p3 = Vector3Add(wp, Vector3Add(Vector3Scale(axX, -lWorld), Vector3Scale(axY,  wWorld)));
            unsigned char cV = (unsigned char)(Clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
            unsigned char cZ = (unsigned char)(Clamp(z, 0.0f, 1.0f) * 255.0f + 0.5f);
            unsigned char cK = (unsigned char)(Clamp(k, 0.0f, 1.0f) * 255.0f + 0.5f);
            unsigned char cW = (unsigned char)(Clamp(wt, 0.0f, 1.0f) * 255.0f + 0.5f);

            rlCheckRenderBatchLimit(4);
            rlColor4ub(cV, cZ, cK, cW);
            rlNormal3f(1.0f, 0.0f, 0.0f);
            rlTexCoord2f(-1.0f, -1.0f); rlVertex3f(p0.x, p0.y, p0.z);
            rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(p1.x, p1.y, p1.z);
            rlTexCoord2f( 1.0f,  1.0f); rlVertex3f(p2.x, p2.y, p2.z);
            rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(p3.x, p3.y, p3.z);
        }
        rlEnd();
        rlDrawRenderBatchActive();
    }

    rlSetTexture(0);
    SkillManager_EndShader();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

void VFX_ComposeGroundPulse(Vector3 center, VFX_GroundPulsePreset preset, float radius, float t01)
{
    VFX_GroundPulseConfig cfg = VFX_GroundPulse_DefaultConfig(preset);
    cfg.radius = radius;
    VFX_ComposeGroundPulseEx(center, t01, &cfg);
}

int VFX_SpawnGroundPulseEx(Vector3 center, const VFX_GroundPulseConfig *cfgIn)
{
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z)) return 0;
    int slot = 0;
    float best = -1.0f;
    for (int i = 0; i < GP_POOL_MAX; ++i) {
        if (!s_gpPool[i].active) { slot = i; break; }
        float p = s_gpPool[i].duration > 0.0f ? s_gpPool[i].elapsed / s_gpPool[i].duration : 1.0f;
        if (p > best) { best = p; slot = i; }
    }
    VFX_GroundPulseConfig c = cfgIn ? *cfgIn : VFX_GroundPulse_DefaultConfig(VFX_GROUND_PULSE_WATER);
    float dur = (isfinite(c.duration) && c.duration > 0.05f) ? c.duration : GP_DefaultDuration(GP_ValidPreset(c.preset));
    s_gpPool[slot] = (GP_Slot){ .active = true, .center = center, .cfg = c, .elapsed = 0.0f, .duration = dur };
    return slot + 1;
}

int VFX_SpawnGroundPulse(Vector3 center, VFX_GroundPulsePreset preset, float radius, float duration)
{
    VFX_GroundPulseConfig cfg = VFX_GroundPulse_DefaultConfig(preset);
    cfg.radius = radius;
    cfg.duration = duration;
    return VFX_SpawnGroundPulseEx(center, &cfg);
}

static void VC_GroundPulse_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    for (int i = 0; i < GP_POOL_MAX; ++i) {
        if (!s_gpPool[i].active) continue;
        s_gpPool[i].elapsed += dt;
        if (s_gpPool[i].elapsed >= s_gpPool[i].duration) s_gpPool[i].active = false;
    }
}

static void VC_GroundPulse_Draw3D(Camera3D cam)
{
    (void)cam;
    for (int i = 0; i < GP_POOL_MAX; ++i) {
        const GP_Slot *s = &s_gpPool[i];
        if (!s->active) continue;
        float t01 = Clamp(s->elapsed / s->duration, 0.001f, 0.999f);
        VFX_ComposeGroundPulseEx(s->center, t01, &s->cfg);
    }
}
