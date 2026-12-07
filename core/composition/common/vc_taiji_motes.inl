// ── Common Primary: Dual-Polarity Swirling Motes & Ink Droplets ──────────────
// Decomposed from "Nong Mac Hoan The" Layer 6 (whiteParticles + inkParticles).
// Spawns co-swirling rising luminous spirit orbs (VFX_BLEND_PREMULTIPLIED)
// paired with arching ballistic sumi-e ink droplets (VFX_BLEND_ALPHA) matching
// HTML counts (~110 spirit + ~85 ink) and wide vortex splash dynamics.

#define TM_MAX_INST      10

typedef struct {
    bool active;
    Vector3 center;
    VFX_TaijiMotesConfig cfg;
    float elapsed;
    float duration;
    float emitAccum;
} VC_TaijiMotesInst;

typedef struct {
    Color qiStart;
    Color qiEnd;
    Color inkStart;
    Color inkEnd;
    float qiRatio;      // fraction of count allocated to spirit orbs (HTML: 110 / 195 = 0.564)
    float qiEmissive;
} VC_TaijiMotesStyle;

static VC_TaijiMotesInst s_taijiMotes[TM_MAX_INST] = {0};
static VFX_TaijiMotesConfig s_liveTaijiMotesCfg;
static bool s_liveTaijiMotesInit = false;
static unsigned int s_tmRng = 0x5A17C93Du;
static float s_tmPrevPreviewT = 2.0f;

static ForceField s_tmQiField;
static ForceField s_tmInkField;
static bool s_tmFieldsInit = false;

static Texture2D s_tmQiTex = {0};
static Texture2D s_tmInkTex = {0};
static bool s_tmTexInit = false;

static const char *const k_taijiMotesNames[VFX_TAIJI_MOTES_VARIANT_COUNT] = {
    "DUAL INK & QI",
    "INK CALLIGRAPHY SPLASH",
    "SPIRIT QI SWIRL",
    "GOLD YIN YANG",
    "VENOM ICHOR"
};

static const VC_TaijiMotesStyle k_taijiMotesStyles[VFX_TAIJI_MOTES_VARIANT_COUNT] = {
    // DUAL_INK_QI: 110/195 spirit orbs + 85/195 jet ink droplets matching HTML Layer 6
    { { 245, 250, 255, 255 }, { 125, 150, 180, 0 }, { 10, 12, 12, 235 }, { 26, 30, 32, 0 }, 0.56f, 2.2f },
    // INK_SPLASH: heavy dark ink fountain splash + pale jade sparks
    { { 215, 245, 235, 255 }, { 90, 140, 130, 0 },  { 8, 10, 12, 245 },  { 20, 24, 30, 0 }, 0.22f, 1.8f },
    // SPIRIT_SWIRL: dominant azure-white rising orbs + ink anchor specks
    { { 205, 245, 255, 255 }, { 80, 185, 240, 0 },  { 16, 24, 36, 235 }, { 28, 38, 54, 0 }, 0.76f, 2.5f },
    // GOLD_YIN_YANG: imperial gold sparks + obsidian sumi-e ink droplets
    { { 255, 236, 155, 255 }, { 220, 135, 45, 0 },  { 12, 11, 12, 240 }, { 38, 30, 22, 0 }, 0.50f, 2.4f },
    // VENOM_ICHOR: bioluminescent chartreuse venom spores + dark abyssal-jade toxic ichor droplets
    { { 165, 255, 118, 255 }, { 42, 178, 68, 0 },   { 10, 34, 22, 245 }, { 22, 58, 34, 0 }, 0.48f, 2.2f },
};

static float TM_Rand01(void)
{
    s_tmRng ^= s_tmRng << 13;
    s_tmRng ^= s_tmRng >> 17;
    s_tmRng ^= s_tmRng << 5;
    return (float)(s_tmRng & 0x00FFFFFFu) / (float)0x01000000u;
}

static float TM_RandRange(float a, float b)
{
    return a + (b - a) * TM_Rand01();
}

static void TM_EnsureResources(void)
{
    if (!s_tmFieldsInit) {
        ForceField_Clear(&s_tmQiField);
        ForceField_AddLayer(&s_tmQiField, (ForceLayer){
            .type = FORCE_VORTEX_AXIS, .strength = 5.4f, .radius = 0.0f, .falloff = 0.0f
        });
        ForceField_AddLayer(&s_tmQiField, (ForceLayer){
            .type = FORCE_GRAVITY_DIR, .direction = { 0.0f, 1.0f, 0.0f }, .strength = 1.65f
        });
        ForceField_AddLayer(&s_tmQiField, (ForceLayer){
            .type = FORCE_DRAG, .strength = 0.75f
        });
        ForceField_AddLayer(&s_tmQiField, (ForceLayer){
            .type = FORCE_NOISE_CURL, .strength = 0.80f, .noiseScale = 1.3f, .noiseSpeed = 1.1f
        });

        ForceField_Clear(&s_tmInkField);
        ForceField_AddLayer(&s_tmInkField, (ForceLayer){
            .type = FORCE_VORTEX_AXIS, .strength = 3.5f, .radius = 0.0f, .falloff = 0.0f
        });
        ForceField_AddLayer(&s_tmInkField, (ForceLayer){
            .type = FORCE_GRAVITY_DIR, .direction = { 0.0f, -1.0f, 0.0f }, .strength = 8.4f
        });
        ForceField_AddLayer(&s_tmInkField, (ForceLayer){
            .type = FORCE_DRAG, .strength = 0.62f
        });
        ForceField_AddLayer(&s_tmInkField, (ForceLayer){
            .type = FORCE_NOISE_CURL, .strength = 0.45f, .noiseScale = 1.7f, .noiseSpeed = 1.0f
        });
        s_tmFieldsInit = true;
    }

    if (!s_tmTexInit) {
        const int sz = 32;
        Color qiPixels[32 * 32];
        Color inkPixels[32 * 32];
        for (int y = 0; y < sz; y++) {
            for (int x = 0; x < sz; x++) {
                float dx = ((float)x + 0.5f) / (float)sz * 2.0f - 1.0f;
                float dy = ((float)y + 0.5f) / (float)sz * 2.0f - 1.0f;
                float r2 = dx * dx + dy * dy;
                float r = sqrtf(r2);

                // HTML white orb: clean luminous radial gaussian (VFX_BLEND_PREMULTIPLIED handles carrier + core)
                float haloA = expf(-r2 * 5.2f);
                if (r > 0.96f) haloA = 0.0f;
                qiPixels[y * sz + x] = (Color){ 255, 255, 255, (unsigned char)(haloA * 255.0f) };

                // HTML ink drop: keep texel alpha <= 0.58 (148/255) so particle_lit.fs corePin
                // (smoothstep 0.62..0.96) never injects white core wash into pitch-black ink drops!
                float dropA = 1.0f - fminf(1.0f, fmaxf(0.0f, (r2 - 0.28f) / 0.64f));
                dropA = dropA * dropA * (3.0f - 2.0f * dropA);
                inkPixels[y * sz + x] = (Color){ 255, 255, 255, (unsigned char)(dropA * 148.0f) };
            }
        }
        Image qiImg = {
            .data = qiPixels, .width = sz, .height = sz, .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
        };
        Image inkImg = {
            .data = inkPixels, .width = sz, .height = sz, .mipmaps = 1,
            .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
        };
        s_tmQiTex = LoadTextureFromImage(qiImg);
        s_tmInkTex = LoadTextureFromImage(inkImg);
        s_tmTexInit = true;
    }
}

const char *VFX_TaijiMotesVariant_Name(VFX_TaijiMotesVariant v)
{
    if ((int)v < 0 || v >= VFX_TAIJI_MOTES_VARIANT_COUNT) return k_taijiMotesNames[0];
    return k_taijiMotesNames[v];
}

VFX_TaijiMotesConfig VFX_TaijiMotes_DefaultConfig(void)
{
    VFX_TaijiMotesConfig cfg = {
        .variant = VFX_TAIJI_MOTES_DUAL_INK_QI,
        .radius = 2.6f,
        .count = 160,
        .swirlStrength = 1.0f,
        .particleScale = 1.15f
    };
    return cfg;
}

VFX_TaijiMotesConfig *VFX_TaijiMotes_GetLiveConfig(void)
{
    if (!s_liveTaijiMotesInit) {
        s_liveTaijiMotesCfg = VFX_TaijiMotes_DefaultConfig();
        s_liveTaijiMotesInit = true;
    }
    return &s_liveTaijiMotesCfg;
}

int VFX_TaijiMotes_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_TaijiMotesConfig *c = (VFX_TaijiMotesConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Ink & Qi Motes", .type = VFX_PARAM_ENUM,
            .valPtr = &c->variant, .minInt = 0, .maxInt = VFX_TAIJI_MOTES_VARIANT_COUNT - 1,
            .enumNames = k_taijiMotesNames, .enumCount = VFX_TAIJI_MOTES_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Ink & Qi Motes", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.5f, .maxFloat = 7.5f, .stepFloat = 0.25f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Count", .group = "Ink & Qi Motes", .type = VFX_PARAM_INT,
            .valPtr = &c->count, .minInt = 24, .maxInt = 220
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl", .group = "Ink & Qi Motes", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->swirlStrength, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Size Scale", .group = "Ink & Qi Motes", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->particleScale, .minFloat = 0.3f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    return n;
}

static void TM_EmitOneBatch(Vector3 center, int emitCount, const VFX_TaijiMotesConfig *cfg)
{
    TM_EnsureResources();
    VFX_TaijiMotesVariant v = cfg->variant;
    if ((int)v < 0 || v >= VFX_TAIJI_MOTES_VARIANT_COUNT) v = VFX_TAIJI_MOTES_DUAL_INK_QI;
    VC_TaijiMotesStyle st = k_taijiMotesStyles[v];

    float centerFloor = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    float floorY = (centerFloor > -1000.0f ? centerFloor : center.y) + 0.04f;
    float baseR = (cfg->radius > 0.1f) ? cfg->radius : 2.6f;
    float pScale = (cfg->particleScale > 0.1f) ? cfg->particleScale : 1.15f;
    float swirlMul = cfg->swirlStrength;

    s_tmQiField.layers[0].strength = 5.4f * swirlMul;
    s_tmInkField.layers[0].strength = 3.5f * swirlMul;

    int qiCount = (int)roundf((float)emitCount * st.qiRatio);
    int inkCount = emitCount - qiCount;

    for (int i = 0; i < qiCount; i++) {
        float ang = TM_RandRange(0.0f, 2.0f * PI);
        float rr = TM_RandRange(0.25f, baseR * 0.9f);
        float px = center.x + cosf(ang) * rr;
        float pz = center.z + sinf(ang) * rr;
        float localG = VFX_GroundHeightFromMap(px, pz, NULL);
        float localFloor = (localG > -1000.0f) ? (localG + 0.06f) : floorY;
        float py = fmaxf(localFloor, center.y) + TM_RandRange(0.15f, 0.55f);

        // HTML whiteParticles: speed 1.2..6.0 outward + swirling angular motion + gentle rise (0.3..3.1m)
        float radSpeed = TM_RandRange(1.2f, 4.8f);
        float tanSpeed = TM_RandRange(2.4f, 5.2f) * (0.4f + 0.6f * swirlMul);
        float vx = cosf(ang) * radSpeed - sinf(ang) * tanSpeed;
        float vz = sinf(ang) * radSpeed + cosf(ang) * tanSpeed;

        ParticleConfig p = {0};
        p.position = (Vector3){ px, py, pz };
        p.velocity = (Vector3){ vx, TM_RandRange(0.75f, 2.4f), vz };
        p.colorStart = st.qiStart;
        p.colorEnd = st.qiEnd;
        p.radius = TM_RandRange(0.09f, 0.20f) * pScale;
        p.lifetime = TM_RandRange(1.05f, 1.95f);
        p.forceField = &s_tmQiField;
        p.forceAxisOrigin = center;
        p.forceAxisDir = (Vector3){ 0.0f, 1.0f, 0.0f };
        p.stretchStrength = 0.04f;
        p.stretchMinSpeed = 1.4f;
        p.render.texture = s_tmQiTex;
        p.render.blendMode = VFX_BLEND_PREMULTIPLIED;
        p.render.emissiveBoost = st.qiEmissive;
        p.render.unlit = 1;
        SpawnParticle(p);
    }

    for (int i = 0; i < inkCount; i++) {
        float ang = TM_RandRange(0.0f, 2.0f * PI);
        float rr = TM_RandRange(0.20f, baseR * 0.7f);
        float px = center.x + cosf(ang) * rr;
        float pz = center.z + sinf(ang) * rr;
        float localG = VFX_GroundHeightFromMap(px, pz, NULL);
        float localFloor = (localG > -1000.0f) ? (localG + 0.05f) : floorY;
        float py = fmaxf(localFloor, center.y) + TM_RandRange(0.08f, 0.35f);

        // HTML inkParticles: strong outward ballistic splash (2.2..7.4 speed) arcing up and falling
        float radSpeed = TM_RandRange(2.2f, 6.2f);
        float tanSpeed = TM_RandRange(1.8f, 4.2f) * (0.4f + 0.6f * swirlMul);
        float vx = cosf(ang) * radSpeed - sinf(ang) * tanSpeed;
        float vz = sinf(ang) * radSpeed + cosf(ang) * tanSpeed;

        ParticleConfig p = {0};
        p.position = (Vector3){ px, py, pz };
        p.velocity = (Vector3){ vx, TM_RandRange(3.2f, 6.4f), vz };
        p.colorStart = st.inkStart;
        p.colorEnd = st.inkEnd;
        p.radius = TM_RandRange(0.11f, 0.25f) * pScale;
        p.lifetime = TM_RandRange(0.90f, 1.65f);
        p.forceField = &s_tmInkField;
        p.forceAxisOrigin = center;
        p.forceAxisDir = (Vector3){ 0.0f, 1.0f, 0.0f };
        p.collisionEnabled = true;
        p.collisionElasticity = 0.20f;
        p.collisionFloorY = localFloor;
        p.stretchStrength = 0.03f;
        p.stretchMinSpeed = 1.6f;
        p.render.texture = s_tmInkTex;
        p.render.blendMode = VFX_BLEND_ALPHA;
        p.render.emissiveBoost = 0.0f;
        p.render.unlit = 0; // lit path avoids unlit coreTint whitewash inside black ink droplets
        SpawnParticle(p);
    }
}

void VFX_TaijiMotes_Trigger(Vector3 center, const VFX_TaijiMotesConfig *cfgPtr)
{
    VFX_TaijiMotesConfig cfg = cfgPtr ? *cfgPtr : VFX_TaijiMotes_DefaultConfig();
    int cnt = cfg.count;
    if (cnt < 8) cnt = 8;
    if (cnt > 240) cnt = 240;
    TM_EmitOneBatch(center, cnt, &cfg);
}

void VFX_ComposeTaijiMotesEx(Vector3 center, float t01, const VFX_TaijiMotesConfig *cfgPtr)
{
    VFX_TaijiMotesConfig cfg = cfgPtr ? *cfgPtr : VFX_TaijiMotes_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    if (t01 < s_tmPrevPreviewT - 0.15f) {
        int burst = (cfg.count * 2) / 3;
        if (burst < 16) burst = 16;
        TM_EmitOneBatch(center, burst, &cfg);
    }
    s_tmPrevPreviewT = t01;
}

void VFX_ComposeTaijiMotes(Vector3 center, float radius, float t01, VFX_TaijiMotesVariant variant)
{
    VFX_TaijiMotesConfig cfg = VFX_TaijiMotes_DefaultConfig();
    cfg.variant = variant;
    if (radius > 0.1f) cfg.radius = radius;
    VFX_ComposeTaijiMotesEx(center, t01, &cfg);
}

int VFX_TaijiMotes_SpawnEx(Vector3 center, const VFX_TaijiMotesConfig *cfgPtr, float duration)
{
    int slot = -1;
    for (int i = 0; i < TM_MAX_INST; i++) {
        if (!s_taijiMotes[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;
    VFX_TaijiMotesConfig cfg = cfgPtr ? *cfgPtr : VFX_TaijiMotes_DefaultConfig();
    s_taijiMotes[slot].active = true;
    s_taijiMotes[slot].center = center;
    s_taijiMotes[slot].cfg = cfg;
    s_taijiMotes[slot].elapsed = 0.0f;
    s_taijiMotes[slot].duration = (duration > 0.05f) ? duration : 1.85f;
    s_taijiMotes[slot].emitAccum = 0.0f;

    int initialBurst = (cfg.count * 2) / 3;
    if (initialBurst < 16) initialBurst = 16;
    TM_EmitOneBatch(center, initialBurst, &cfg);
    return slot;
}

int VFX_TaijiMotes_Spawn(Vector3 center, float radius, float duration, VFX_TaijiMotesVariant variant)
{
    VFX_TaijiMotesConfig cfg = VFX_TaijiMotes_DefaultConfig();
    cfg.variant = variant;
    if (radius > 0.1f) cfg.radius = radius;
    return VFX_TaijiMotes_SpawnEx(center, &cfg, duration);
}

void VFX_TaijiMotes_Kill(int handle)
{
    if (handle >= 0 && handle < TM_MAX_INST) s_taijiMotes[handle].active = false;
}

void VC_TaijiMotes_Update(float dt)
{
    for (int i = 0; i < TM_MAX_INST; i++) {
        if (!s_taijiMotes[i].active) continue;
        s_taijiMotes[i].elapsed += dt;
        float t01 = s_taijiMotes[i].elapsed / s_taijiMotes[i].duration;
        if (t01 < 0.40f) {
            float trickleCount = (float)s_taijiMotes[i].cfg.count * 0.35f;
            float rate = trickleCount / (s_taijiMotes[i].duration * 0.40f);
            s_taijiMotes[i].emitAccum += rate * dt;
            int emitNow = (int)s_taijiMotes[i].emitAccum;
            if (emitNow >= 2) {
                s_taijiMotes[i].emitAccum -= (float)emitNow;
                TM_EmitOneBatch(s_taijiMotes[i].center, emitNow, &s_taijiMotes[i].cfg);
            }
        }
        if (s_taijiMotes[i].elapsed >= s_taijiMotes[i].duration) {
            s_taijiMotes[i].active = false;
        }
    }
}

void VC_TaijiMotes_Draw3D(Camera3D cam)
{
    (void)cam;
}
