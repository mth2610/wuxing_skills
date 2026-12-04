// Chấn Khí disc: a planar pressure field and a curved lip on its leading edge.
#define SHOCKWAVE_DISC_MAX_SLICES 96
#define SHOCKWAVE_RIM_STEPS  8
#define SHOCKWAVE_POOL_MAX   16

typedef struct {
    Vector3 primary, highlight, shadow;
    float swirl, seconds;
} ShockwaveStyle;

static const ShockwaveStyle k_shockwaveStyles[VFX_SHOCKWAVE_VARIANT_COUNT] = {
    [VFX_SHOCKWAVE_SWORD_QI]    = {{0.10f, 0.55f, 1.00f}, {0.90f, 0.98f, 1.00f}, {0.02f, 0.16f, 0.52f},  2.8f, 1.9f},
    [VFX_SHOCKWAVE_GOLD]        = {{1.00f, 0.55f, 0.08f}, {1.00f, 0.94f, 0.66f}, {0.55f, 0.16f, 0.01f},  1.2f, 2.4f},
    [VFX_SHOCKWAVE_BLOOD]       = {{0.90f, 0.03f, 0.10f}, {1.00f, 0.43f, 0.29f}, {0.36f, 0.00f, 0.03f}, -3.2f, 2.2f},
    [VFX_SHOCKWAVE_FROST]       = {{0.22f, 0.66f, 1.00f}, {0.91f, 0.99f, 1.00f}, {0.03f, 0.22f, 0.54f},  0.35f, 2.2f},
    [VFX_SHOCKWAVE_THUNDER]     = {{0.52f, 0.20f, 1.00f}, {0.95f, 0.90f, 1.00f}, {0.18f, 0.03f, 0.52f},  0.8f, 1.8f},
    [VFX_SHOCKWAVE_EIGHT_WINDS] = {{0.04f, 0.85f, 0.64f}, {0.86f, 1.00f, 0.96f}, {0.01f, 0.28f, 0.24f},  1.0f, 2.7f},
};

static const char *k_shockwaveNames[VFX_SHOCKWAVE_VARIANT_COUNT] = {
    "KIEM KHI TRAM", "KIM QUANG CHAN", "HUYET MA SAT", "HAN BANG CHAN",
    "CUU THIEN LOI KIEP", "BAT PHUONG CHAN"
};

static VFX_ShockwaveVariant Shockwave_ValidateVariant(VFX_ShockwaveVariant variant)
{
    return (unsigned int)variant < VFX_SHOCKWAVE_VARIANT_COUNT ? variant : VFX_SHOCKWAVE_GOLD;
}

static ShockwaveStyle Shockwave_GetStyle(VFX_ShockwaveVariant variant, VC_MaterialId mat)
{
    ShockwaveStyle style = k_shockwaveStyles[variant];
    if (mat != VC_MAT_COUNT) {
        const VFX_ElementMaterial *material = VFX_Material(mat);
        Vector4 body = ColorNormalize(material->body);
        Vector4 glow = ColorNormalize(material->glow);
        style.primary = (Vector3){glow.x, glow.y, glow.z};
        style.highlight = Vector3Lerp(style.primary, (Vector3){1.0f, 1.0f, 1.0f}, 0.65f);
        style.shadow = Vector3Scale((Vector3){body.x, body.y, body.z}, 0.46f);
    }
    return style;
}

static float Shockwave_Seed(Vector3 center, unsigned int seed)
{
    float phase = seed != 0 ? (float)(seed & 0xFFFFu) * 0.6180339f
                           : fabsf(center.x * 13.7f + center.y * 3.1f + center.z * 7.3f);
    return fmodf(phase, 17.0f);
}

static float Shockwave_Front(float t, bool inward)
{
    return inward ? 1.0f - powf(t, 2.45f) : 1.0f - powf(1.0f - t, 3.5f);
}

typedef struct {
    Shader shader;
    int motion, shape, variant, axisA, axisB;
    int primary, highlight, shadow, intensity, emissionPass;
} ShockwaveDiscShader;

static ShockwaveDiscShader s_shockwaveDisc;
static bool s_shockwaveTuningInit;
static float s_shockwaveBand = 1.0f;
static float s_shockwaveThickness = 1.0f;
static float s_shockwaveAlpha = 1.0f;

static void Shockwave_InitShader(void)
{
    ShockwaveDiscShader *s = &s_shockwaveDisc;
    if (s->shader.id != 0) return;
    s->shader = ResourceManager_LoadShader("core/shaders/shockwave_disc.vs",
                                          "core/shaders/shockwave_disc.fs");
    if (s->shader.id == 0) return;
    s->motion       = GetShaderLocation(s->shader, "u_motion");
    s->shape        = GetShaderLocation(s->shader, "u_shape");
    s->variant      = GetShaderLocation(s->shader, "u_variant");
    s->axisA        = GetShaderLocation(s->shader, "u_axisA");
    s->axisB        = GetShaderLocation(s->shader, "u_axisB");
    s->primary      = GetShaderLocation(s->shader, "u_primary");
    s->highlight    = GetShaderLocation(s->shader, "u_highlight");
    s->shadow       = GetShaderLocation(s->shader, "u_shadow");
    s->intensity    = GetShaderLocation(s->shader, "u_intensity");
    s->emissionPass = GetShaderLocation(s->shader, "u_emissionPass");
}

VFX_ShockwaveDesc VFX_Shockwave_DefaultDesc(VFX_ShockwaveVariant variant)
{
    return (VFX_ShockwaveDesc){
        .variant = Shockwave_ValidateVariant(variant),
        .intensity = 1.0f, .thickness = 1.0f, .arcSpan = 2.0f * PI,
        .arcForward = {0.0f, 0.0f, 1.0f},
    };
}

const char *VFX_ShockwaveVariant_Name(VFX_ShockwaveVariant variant)
{
    return k_shockwaveNames[Shockwave_ValidateVariant(variant)];
}

static int Shockwave_PresetParams(void *variant, float *intensity, const char *group,
                                 VFX_ParamDef *out, int max)
{
    if (!out || max <= 0) return 0;
    out[0] = (VFX_ParamDef){
        .name = "Preset", .group = group, .type = VFX_PARAM_ENUM, .valPtr = variant,
        .enumNames = k_shockwaveNames, .enumCount = VFX_SHOCKWAVE_VARIANT_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCKWAVE_VARIANT_COUNT - 1, .stepFloat = 1.0f
    };
    if (max == 1) return 1;
    out[1] = (VFX_ParamDef){
        .name = "Intensity", .group = group, .type = VFX_PARAM_FLOAT, .valPtr = intensity,
        .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    return 2;
}

int VFX_Shockwave_GetParams(VFX_ShockwaveDesc *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg) return 0;
    int n = Shockwave_PresetParams(&cfg->variant, &cfg->intensity, "Shockwave", out, max);
    if (n < max && out) out[n++] = (VFX_ParamDef){
        .name = "Thickness", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->thickness, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max && out) out[n++] = (VFX_ParamDef){
        .name = "Arc Span", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->arcSpan, .minFloat = 0.5f, .maxFloat = 2.0f * PI, .stepFloat = 0.25f
    };
    if (n < max && out) out[n++] = (VFX_ParamDef){
        .name = "Inward", .group = "Shockwave", .type = VFX_PARAM_BOOL, .valPtr = &cfg->inward
    };
    return n;
}

// Terrain conform: a flat disc is cut by any ground that rises above its plane.
// Heights are sampled once per frame on a 24-point ring (ground queries are
// raycasts - never per vertex) and blended radially from the centre.
#define SHOCKWAVE_TERRAIN_SAMPLES 24
typedef struct {
    bool on;
    float refRadius;
    float dy[SHOCKWAVE_TERRAIN_SAMPLES + 1];
} ShockwaveTerrain;
static ShockwaveTerrain s_shockTerrain;

static float Shockwave_TerrainOffset(float turns, float radius)
{
    if (!s_shockTerrain.on) return 0.0f;
    float u = turns - floorf(turns);
    float f = u * (float)SHOCKWAVE_TERRAIN_SAMPLES;
    int i = (int)f;
    if (i >= SHOCKWAVE_TERRAIN_SAMPLES) i = SHOCKWAVE_TERRAIN_SAMPLES - 1;
    float t = f - (float)i;
    float d = s_shockTerrain.dy[i] + (s_shockTerrain.dy[i + 1] - s_shockTerrain.dy[i]) * t;
    float k = radius / s_shockTerrain.refRadius;
    return d * (k < 0.0f ? 0.0f : (k > 1.5f ? 1.5f : k));
}

static void Shockwave_SampleTerrain(Vector3 center, Vector3 n, Vector3 axisA, Vector3 axisB,
                                    float ringRadius)
{
    s_shockTerrain.on = false;
    if (n.y < 0.7f) return;                      // wall/tilted discs keep their plane
    float g0 = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    if (!(g0 > -1000.0f)) return;
    s_shockTerrain.refRadius = fmaxf(ringRadius, 0.25f);
    for (int i = 0; i < SHOCKWAVE_TERRAIN_SAMPLES; ++i) {
        float a = 2.0f * PI * (float)i / (float)SHOCKWAVE_TERRAIN_SAMPLES;
        float x = center.x + (axisA.x * cosf(a) + axisB.x * sinf(a)) * s_shockTerrain.refRadius;
        float z = center.z + (axisA.z * cosf(a) + axisB.z * sinf(a)) * s_shockTerrain.refRadius;
        float g = VFX_GroundHeightFromMap(x, z, NULL);
        s_shockTerrain.dy[i] = (g > -1000.0f) ? g - g0 : 0.0f;
    }
    s_shockTerrain.dy[SHOCKWAVE_TERRAIN_SAMPLES] = s_shockTerrain.dy[0];
    s_shockTerrain.on = true;
}

static void Shockwave_DiscVertex(Vector3 center, Vector3 normal, Vector3 ray,
                                 float radius, float u, float v)
{
    Vector3 p = Vector3Add(center, Vector3Scale(ray, radius));
    p.y += Shockwave_TerrainOffset(u, radius);
    rlNormal3f(normal.x, normal.y, normal.z);
    rlTexCoord2f(u, v);
    rlVertex3f(p.x, p.y, p.z);
}

static void Shockwave_DrawDisc(Vector3 center, Vector3 normal, Vector3 axisA, Vector3 axisB,
                               float radius, float front, float halfHeight, bool inward,
                               float arcCenter, float arcHalfSpan, int slices)
{
    Vector3 rays[SHOCKWAVE_DISC_MAX_SLICES + 1];
    float turns[SHOCKWAVE_DISC_MAX_SLICES + 1];
    for (int i = 0; i <= slices; ++i) {
        float u = arcCenter + arcHalfSpan * (2.0f * (float)i / (float)slices - 1.0f);
        turns[i] = u;
        rays[i] = Vector3Add(Vector3Scale(axisA, cosf(u * 2.0f * PI)),
                            Vector3Scale(axisB, sinf(u * 2.0f * PI)));
    }

    float outer = fminf(front + 0.23f, 1.17f);
    rlCheckRenderBatchLimit(slices * (SHOCKWAVE_RIM_STEPS + 1) * 4);
    rlBegin(RL_QUADS);
    for (int i = 0; i < slices; ++i) {
        Shockwave_DiscVertex(center, normal, rays[i], 0.0f, turns[i], 0.0f);
        Shockwave_DiscVertex(center, normal, rays[i + 1], 0.0f, turns[i + 1], 0.0f);
        Shockwave_DiscVertex(center, normal, rays[i + 1], radius * outer, turns[i + 1], outer);
        Shockwave_DiscVertex(center, normal, rays[i], radius * outer, turns[i], outer);
    }

    // The lip is widest in the disc plane and turns back on both sides.
    float direction = inward ? -1.0f : 1.0f;
    for (int j = 0; j < SHOCKWAVE_RIM_STEPS; ++j) {
        float v0 = (float)j / (float)SHOCKWAVE_RIM_STEPS;
        float v1 = (float)(j + 1) / (float)SHOCKWAVE_RIM_STEPS;
        float h0 = v0 * 2.0f - 1.0f, h1 = v1 * 2.0f - 1.0f;
        Vector3 c0 = Vector3Add(center, Vector3Scale(normal, halfHeight * h0));
        Vector3 c1 = Vector3Add(center, Vector3Scale(normal, halfHeight * h1));
        float r0 = radius * front * (1.0f - direction * 0.14f * h0 * h0);
        float r1 = radius * front * (1.0f - direction * 0.14f * h1 * h1);
        float slope = direction * 0.28f * radius * front / halfHeight;
        Vector3 down = Vector3Scale(normal, h0 * slope);
        Vector3 up = Vector3Scale(normal, h1 * slope);
        for (int i = 0; i < slices; ++i) {
            // Negative V distinguishes the lip from the planar radius.
            Shockwave_DiscVertex(c0, Vector3Add(rays[i], down), rays[i], r0, turns[i], -1.0f - v0);
            Shockwave_DiscVertex(c0, Vector3Add(rays[i + 1], down), rays[i + 1], r0, turns[i + 1], -1.0f - v0);
            Shockwave_DiscVertex(c1, Vector3Add(rays[i + 1], up), rays[i + 1], r1, turns[i + 1], -1.0f - v1);
            Shockwave_DiscVertex(c1, Vector3Add(rays[i], up), rays[i], r1, turns[i], -1.0f - v1);
        }
    }
    rlEnd();
}

void VFX_ComposeShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                            float radius, float t01, const VFX_ShockwaveDesc *desc)
{
    if (!(t01 > 0.0f && t01 < 1.0f)) return;
    if (!(radius > 0.0f)) radius = 3.0f;
    if (!s_shockwaveTuningInit) {
        Tuning_RegisterFloat("shock_band", &s_shockwaveBand, 1.0f);
        Tuning_RegisterFloat("shock_thick", &s_shockwaveThickness, 1.0f);
        Tuning_RegisterFloat("shock_alpha", &s_shockwaveAlpha, 1.0f);
        s_shockwaveTuningInit = true;
    }
    Shockwave_InitShader();
    const ShockwaveDiscShader *s = &s_shockwaveDisc;
    Shader shader = s->shader;
    if (shader.id == 0 || s->motion < 0 || s->emissionPass < 0) return;

    VFX_ShockwaveDesc d = desc ? *desc : VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    int variant = Shockwave_ValidateVariant(d.variant);
    ShockwaveStyle style = Shockwave_GetStyle((VFX_ShockwaveVariant)variant, mat);
    if (Vector3LengthSqr(normal) < 1e-8f) normal = (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 n = Vector3Normalize(normal);
    if (fabsf(n.y) > 0.7f) {
        if (n.y < 0.0f) n = Vector3Negate(n);
        center = Vector3Add(center, Vector3Scale(n, 0.05f));
    }
    Vector3 axisA, axisB;
    VC_PlaneFrame(n, &axisA, &axisB);

    float front = fmaxf(0.004f, Shockwave_Front(t01, d.inward));
    float thickness = d.thickness > 0.01f ? d.thickness : 1.0f;
    float halfHeight = fmaxf(0.002f, radius * (0.119f - 0.042f * t01) *
                       SmoothStep01(t01 / 0.13f) * thickness * fmaxf(0.0f, s_shockwaveThickness));
    float intensity = (d.intensity > 0.01f ? d.intensity : 1.0f) * s_shockwaveAlpha;
    if (intensity <= 0.004f) return;
    float arcHalfSpan = d.arcSpan > 0.0f ? Clamp(d.arcSpan / (4.0f * PI), 0.001f, 0.5f) : 0.5f;
    float arcCenter = 0.0f;
    if (arcHalfSpan < 0.499f) {
        float fa = Vector3DotProduct(d.arcForward, axisA), fb = Vector3DotProduct(d.arcForward, axisB);
        if (fa * fa + fb * fb > 1e-6f) arcCenter = atan2f(fb, fa) / (2.0f * PI);
    } else {
        arcHalfSpan = 0.5f;
    }
    int quality = GfxQuality_Get();
    int slices = quality >= GFX_HIGH ? SHOCKWAVE_DISC_MAX_SLICES : (quality >= GFX_MED ? 64 : 40);
    int arcSlices = (int)ceilf((float)slices * arcHalfSpan * 2.0f);
    Vector4 motion = {t01, front, Shockwave_Seed(center, d.seed), style.swirl};
    Vector4 shape = {radius, d.inward ? -1.0f : 1.0f, arcCenter, arcHalfSpan};
    Vector3 gains = {intensity, fmaxf(0.15f, s_shockwaveBand), style.seconds};
    Shockwave_SampleTerrain(center, n, axisA, axisB, radius * front);
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();

    for (int pass = 0; pass < 2; ++pass) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED, false);
        SkillManager_BeginShader(shader);
        SetShaderValue(shader, s->motion, &motion, SHADER_UNIFORM_VEC4);
        SetShaderValue(shader, s->shape, &shape, SHADER_UNIFORM_VEC4);
        SetShaderValue(shader, s->variant, &variant, SHADER_UNIFORM_INT);
        SetShaderValue(shader, s->axisA, &axisA, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->axisB, &axisB, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->primary, &style.primary, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->highlight, &style.highlight, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->shadow, &style.shadow, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->intensity, &gains, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->emissionPass, &pass, SHADER_UNIFORM_INT);
        Shockwave_DrawDisc(center, n, axisA, axisB, radius, front, halfHeight, d.inward,
                          arcCenter, arcHalfSpan, arcSlices < 6 ? 6 : arcSlices);
        rlDrawRenderBatchActive();
        SkillManager_EndShader();
        VFXRender_EndDraw(&scope);
    }

    s_shockTerrain.on = false;
    rlEnableBackfaceCulling();
    rlDrawRenderBatchActive();
}

void VFX_ComposeShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float t01)
{
    VFX_ComposeShockwaveEx(center, normal, mat, radius, t01, NULL);
}

typedef struct {
    bool active;
    Vector3 center, normal;
    VC_MaterialId mat;
    float radius, elapsed, duration;
    VFX_ShockwaveDesc desc;
} ShockwaveSlot;

static ShockwaveSlot s_shockwavePool[SHOCKWAVE_POOL_MAX];
static unsigned int s_shockwaveSeedSalt = 1u;

int VFX_SpawnShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float duration, const VFX_ShockwaveDesc *desc)
{
    int slot = 0;
    float maxProgress = -1.0f;
    for (int i = 0; i < SHOCKWAVE_POOL_MAX; ++i) {
        const ShockwaveSlot *candidate = &s_shockwavePool[i];
        if (!candidate->active) {
            slot = i;
            break;
        }
        float progress = candidate->elapsed / candidate->duration;
        if (progress > maxProgress) {
            maxProgress = progress;
            slot = i;
        }
    }
    VFX_ShockwaveDesc d = desc ? *desc : VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    if (d.seed == 0) {
        unsigned int posHash = (unsigned int)fabsf(center.x * 137.0f + center.y * 31.0f + center.z * 73.0f);
        d.seed = (posHash + s_shockwaveSeedSalt++ * 2654435761u) | 1u;
    }
    s_shockwavePool[slot] = (ShockwaveSlot){
        .active = true, .center = center, .normal = normal, .mat = mat,
        .radius = radius > 0.1f ? radius : 1.2f,
        .duration = duration > 0.06f ? duration : 0.35f, .desc = d
    };
    return slot + 1;
}

int VFX_SpawnShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat,
                        float radius, float duration)
{
    return VFX_SpawnShockwaveEx(center, normal, mat, radius, duration, NULL);
}

static void Shockwave_Update(float dt)
{
    for (int i = 0; i < SHOCKWAVE_POOL_MAX; ++i) {
        ShockwaveSlot *wave = &s_shockwavePool[i];
        if (!wave->active) continue;
        wave->elapsed += dt;
        if (wave->elapsed >= wave->duration) wave->active = false;
    }
}

static void Shockwave_DrawPool(void)
{
    for (int i = 0; i < SHOCKWAVE_POOL_MAX; ++i) {
        const ShockwaveSlot *wave = &s_shockwavePool[i];
        if (!wave->active) continue;
        VFX_ComposeShockwaveEx(wave->center, wave->normal, wave->mat, wave->radius,
                              wave->elapsed / wave->duration, &wave->desc);
    }
}
