// Directional pressure fronts and wakes. Each preset submits one translucent mesh.

#include "core/emitter/mesh_surface_source.h"

#define VC_SHOCKCONE_MAX 12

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
    int wave;
    int cruise; // u_cruise: (flow time, enabled) — absent loc = legacy flow
} VC_ShockConeShader;

static VC_MartialShockConeInst s_shockCones[VC_SHOCKCONE_MAX] = {0};
static VC_ShockConeShader s_shockConeShader = {0};
static VFX_MartialShockConeConfig s_liveShockConeCfg;
static bool s_liveShockConeInit = false;
static unsigned int s_shockConeSeedSalt = 1u;
static float s_shockConeAnimTime = 0.0f; // accumulated in Update; drives cruise flow for immediate-mode callers

static const char *const k_shockConePresetNames[VFX_SHOCKCONE_PRESET_COUNT] = {
    [VFX_SHOCKCONE_PRESSURE_FRONT] = "PRESSURE FRONT",
    [VFX_SHOCKCONE_HELICAL_WAKE] = "HELICAL WAKE",
    [VFX_SHOCKCONE_GROUND_BREAKER] = "GROUND BREAKER",
    [VFX_SHOCKCONE_TWIN_PULSE] = "TWIN PULSE",
    [VFX_SHOCKCONE_NEEDLE_FRONT] = "NEEDLE FRONT",
    [VFX_SHOCKCONE_GLIDING] = "GLIDING"
};

static const VFX_MartialShockConeConfig k_shockConePresets[VFX_SHOCKCONE_PRESET_COUNT] = {
    [VFX_SHOCKCONE_PRESSURE_FRONT] = {
        .preset = VFX_SHOCKCONE_PRESSURE_FRONT, .material = VC_MAT_METAL,
        .length = 2.65f, .maxRadius = 1.04f, .intensity = 1.0f, .swirl = 0.65f,
        .showRings = true, .showStreaks = true
    },
    [VFX_SHOCKCONE_HELICAL_WAKE] = {
        .preset = VFX_SHOCKCONE_HELICAL_WAKE, .material = VC_MAT_WOOD,
        .length = 3.0f, .maxRadius = 1.02f, .intensity = 1.10f, .swirl = 1.60f
    },
    [VFX_SHOCKCONE_GROUND_BREAKER] = {
        .preset = VFX_SHOCKCONE_GROUND_BREAKER, .material = VC_MAT_EARTH,
        .length = 2.35f, .maxRadius = 1.66f, .intensity = 1.24f
    },
    [VFX_SHOCKCONE_TWIN_PULSE] = {
        .preset = VFX_SHOCKCONE_TWIN_PULSE, .material = VC_MAT_WATER,
        .length = 2.80f, .maxRadius = 1.16f, .intensity = 1.23f, .swirl = 0.13f,
        .showRings = true
    },
    [VFX_SHOCKCONE_NEEDLE_FRONT] = {
        .preset = VFX_SHOCKCONE_NEEDLE_FRONT, .material = VC_MAT_FIRE,
        .length = 3.20f, .maxRadius = 0.58f, .intensity = 1.18f, .swirl = 0.24f,
        .showStreaks = true
    },
    [VFX_SHOCKCONE_GLIDING] = {
        .preset = VFX_SHOCKCONE_GLIDING, .material = VC_MAT_METAL,
        .length = 3.10f, .maxRadius = 0.72f, .intensity = 1.15f, .swirl = 0.35f,
        .showStreaks = true, .cruise = true
    }
};

static const char *const k_shockConeMatNames[VC_MAT_COUNT] = {
    [VC_MAT_FIRE] = "FIRE", [VC_MAT_ICE] = "ICE", [VC_MAT_WATER] = "WATER",
    [VC_MAT_LIGHTNING] = "LIGHTNING", [VC_MAT_EARTH] = "EARTH", [VC_MAT_WOOD] = "WOOD",
    [VC_MAT_METAL] = "METAL", [VC_MAT_TAIJI] = "TAIJI", [VC_MAT_HOLY] = "HOLY",
    [VC_MAT_VOID] = "VOID", [VC_MAT_POISON] = "POISON", [VC_MAT_QI] = "QI"
};

static VFX_MartialShockConePreset MSC_ValidPreset(VFX_MartialShockConePreset preset)
{
    return (unsigned int)preset < VFX_SHOCKCONE_PRESET_COUNT ? preset : VFX_SHOCKCONE_PRESSURE_FRONT;
}

const char *VFX_MartialShockConePreset_Name(VFX_MartialShockConePreset preset)
{
    return k_shockConePresetNames[MSC_ValidPreset(preset)];
}

VFX_MartialShockConeConfig VFX_MartialShockCone_DefaultConfig(void)
{
    return k_shockConePresets[VFX_SHOCKCONE_PRESSURE_FRONT];
}

void VFX_MartialShockCone_ApplyPreset(VFX_MartialShockConeConfig *cfg, VFX_MartialShockConePreset preset)
{
    if (cfg) *cfg = k_shockConePresets[MSC_ValidPreset(preset)];
}

VFX_MartialShockConeConfig *VFX_MartialShockCone_GetLiveConfig(void)
{
    if (!s_liveShockConeInit) {
        s_liveShockConeCfg = VFX_MartialShockCone_DefaultConfig();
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
            .valPtr = &cfg->material, .minInt = 0, .maxInt = VC_MAT_COUNT - 1,
            .enumNames = k_shockConeMatNames, .enumCount = VC_MAT_COUNT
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
    if (n < maxParams && cfg->preset != VFX_SHOCKCONE_GROUND_BREAKER) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->swirl, .minFloat = 0.0f, .maxFloat = 2.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams && (cfg->preset == VFX_SHOCKCONE_PRESSURE_FRONT ||
                          cfg->preset == VFX_SHOCKCONE_HELICAL_WAKE ||
                          cfg->preset == VFX_SHOCKCONE_TWIN_PULSE)) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Secondary Collar", .group = "Layers", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->showRings
        };
    }
    if (n < maxParams && (cfg->preset == VFX_SHOCKCONE_PRESSURE_FRONT ||
                          cfg->preset == VFX_SHOCKCONE_NEEDLE_FRONT)) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Velocity Streaks", .group = "Layers", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->showStreaks
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Cruise (hold + flow)", .group = "Mode", .type = VFX_PARAM_BOOL,
            .valPtr = &cfg->cruise
        };
    }
    return n;
}

static void MSC_InitShader(void)
{
    if (s_shockConeShader.shader.id != 0) return;
    Shader shader = ResourceManager_LoadShader("core/shaders/martial_shockcone.vs",
                                               "core/shaders/martial_shockcone.fs");
    if (shader.id == 0) return;
    s_shockConeShader = (VC_ShockConeShader){
        .shader = shader,
        .bodyColor = GetShaderLocation(shader, "u_bodyColor"),
        .glowColor = GetShaderLocation(shader, "u_glowColor"),
        .wave = GetShaderLocation(shader, "u_wave"),
        .cruise = GetShaderLocation(shader, "u_cruise")
    };
}

static bool MSC_HasShader(void)
{
    return s_shockConeShader.shader.id != 0 &&
           s_shockConeShader.bodyColor >= 0 &&
           s_shockConeShader.glowColor >= 0 &&
           s_shockConeShader.wave >= 0;
}

static void MSC_SetUniforms(const VFX_ElementMaterial *material, float t, float seed,
                            float intensity, float swirl, float flowT, bool cruise)
{
    Vector4 body = ColorNormalize(material->body);
    Vector4 glow = ColorNormalize(material->glow);
    Vector3 bodyRgb = {body.x, body.y, body.z};
    Vector3 glowRgb = {glow.x, glow.y, glow.z};
    Vector4 wave = {t, seed, intensity, swirl};
    Vector2 cruiseVec = {flowT, cruise ? 1.0f : 0.0f};
    Shader shader = s_shockConeShader.shader;
    SetShaderValue(shader, s_shockConeShader.bodyColor, &bodyRgb, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s_shockConeShader.glowColor, &glowRgb, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s_shockConeShader.wave, &wave, SHADER_UNIFORM_VEC4);
    if (s_shockConeShader.cruise >= 0)
        SetShaderValue(shader, s_shockConeShader.cruise, &cruiseVec, SHADER_UNIFORM_VEC2);
}

typedef enum {
    MSC_BOW, MSC_COLLAR, MSC_HELIX, MSC_DUST, MSC_STREAK
} MSC_Surface; // Keep in sync with martial_shockcone.fs.

typedef struct {
    Vector3 origin, forward, right, up;
    float length, radius, phase;
} MSC_Frame;

typedef struct {
    Vector3 pos, normal;
} MSC_Vertex;

typedef struct {
    float z, radius, angle, span;
    float normalZ, normalR;
} MSC_Section;

#define MSC_SLICES 24

static Vector3 MSC_Axis(Vector3 dir)
{
    return (Vector3LengthSqr(dir) > 1e-5f) ? Vector3Normalize(dir) : (Vector3){0, 0, 1};
}

static float MSC_Envelope(float t, float attack, float release)
{
    float in = Clamp(t / attack, 0.0f, 1.0f);
    float out = Clamp((1.0f - t) / (1.0f - release), 0.0f, 1.0f);
    return in * in * (3.0f - 2.0f * in) * out * out * (3.0f - 2.0f * out);
}

static unsigned char MSC_Pack(float v)
{
    return (unsigned char)(Clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
}

static void MSC_Emit(MSC_Vertex vertex, float u, float v, unsigned char weight)
{
    Vector3 n = vertex.normal;
    rlColor4ub(MSC_Pack(n.x * 0.5f + 0.5f), MSC_Pack(n.y * 0.5f + 0.5f),
               MSC_Pack(n.z * 0.5f + 0.5f), weight);
    rlTexCoord2f(u, v);
    rlVertex3f(vertex.pos.x, vertex.pos.y, vertex.pos.z);
}

static void MSC_EmitStrip(const MSC_Vertex *a, const MSC_Vertex *b, int slices,
                          MSC_Surface surface, float v0, float v1, unsigned char weight)
{
    // The integer part selects the surface, the first half of the interval holds its UV.
    float step = 0.5f / (float)slices;
    for (int i = 0; i < slices; ++i) {
        float u0 = (float)surface + i * step;
        float u1 = (float)surface + (i + 1) * step;
        MSC_Emit(a[i], u0, v0, weight);
        MSC_Emit(a[i + 1], u1, v0, weight);
        MSC_Emit(b[i + 1], u1, v1, weight);
        MSC_Emit(b[i], u0, v1, weight);
    }
}

static void MSC_DrawSweep(const MSC_Frame *f, const MSC_Section *sections, int rings,
                          int slices, MSC_Surface surface, float weight, float ripple)
{
    MSC_Vertex rows[2][MSC_SLICES + 1];
    unsigned char alpha = MSC_Pack(weight);
    if (!alpha) return;

    for (int j = 0; j <= rings; ++j) {
        const MSC_Section *section = &sections[j];
        float v = (float)j / (float)rings;
        MSC_Vertex *row = rows[j & 1];
        Vector3 center = Vector3Add(f->origin, Vector3Scale(f->forward, section->z));
        for (int i = 0; i <= slices; ++i) {
            // Close full circles with exactly the first sample to avoid a seam.
            if (i == slices && section->span == 2.0f * PI) {
                row[i] = row[0];
                break;
            }
            float a = section->angle + section->span * ((float)i / (float)slices - 0.5f);
            float x = cosf(a);
            float y = sinf(a);
            float perturb = sinf(3.0f * a + f->phase + v * 2.4f) +
                            0.45f * sinf(7.0f * a - f->phase * 0.7f - v * 4.3f);
            float r = section->radius * (1.0f + ripple * perturb);
            Vector3 radial = Vector3Add(Vector3Scale(f->right, x), Vector3Scale(f->up, y));
            row[i].pos = Vector3Add(center, Vector3Scale(radial, r));
            if (surface == MSC_HELIX) {
                float across = (float)i / (float)slices - 0.5f;
                row[i].pos = Vector3Add(row[i].pos, Vector3Add(
                    Vector3Scale(f->forward, across * r * 0.48f),
                    Vector3Scale(radial, r * (0.14f - 0.56f * across * across))));
            }
            row[i].normal = Vector3Add(Vector3Scale(f->forward, section->normalZ),
                                       Vector3Scale(radial, section->normalR));
        }
        if (j > 0) {
            MSC_EmitStrip(rows[(j - 1) & 1], row, slices, surface,
                          (float)(j - 1) / (float)rings, v, alpha);
        }
    }
}

static void MSC_DrawBow(const MSC_Frame *f, float front, float depth, float radius,
                        float weight, float ripple)
{
    enum { rings = 9 };
    MSC_Section sections[rings + 1];
    for (int j = 0; j <= rings; ++j) {
        float v = (float)j / rings;
        float root = sqrtf(v);
        float r = root * (0.84f + 0.16f * v);
        // Analytic normal of the rounded ogive, including the nose at r=0.
        Vector2 normal = Vector2Normalize((Vector2){radius * (0.42f + 0.24f * v), depth * root});
        sections[j] = (MSC_Section){
            front - depth * v, radius * r, 0.0f, 2.0f * PI, normal.x, normal.y
        };
    }
    MSC_DrawSweep(f, sections, rings, MSC_SLICES, MSC_BOW, weight, ripple);
}

static void MSC_DrawCollar(const MSC_Frame *f, float front, float radius, float depth,
                           float opening, float weight)
{
    enum { rings = 5 };
    MSC_Section sections[rings + 1];
    for (int j = 0; j <= rings; ++j) {
        float v = (float)j / rings;
        float r = radius * Lerp(opening, 1.0f, v);
        float slope = depth * (0.18f + 1.64f * v);
        Vector2 normal = Vector2Normalize((Vector2){radius * (1.0f - opening), slope});
        sections[j] = (MSC_Section){
            front - depth * v * (0.18f + 0.82f * v), r, 0.0f, 2.0f * PI, normal.x, normal.y
        };
    }
    MSC_DrawSweep(f, sections, rings, MSC_SLICES, MSC_COLLAR, weight, 0.049f);
}

static void MSC_DrawHelix(const MSC_Frame *f, float front, float reach, float radius,
                          float time, float turns, float weight)
{
    enum { rings = 26 };
    MSC_Section sections[rings + 1];
    for (int strand = 0; strand < 3; ++strand) {
        for (int j = 0; j <= rings; ++j) {
            float v = (float)j / rings;
            float span = 1.42f - 0.52f * v + 0.27f * sinf(v * PI);
            sections[j] = (MSC_Section){
                front - reach * v,
                radius * (0.16f + 0.92f * v - 0.22f * v * v),
                2.0f * PI * (float)strand / 3.0f + f->phase + 2.0f * PI * turns * v - time * 6.5f,
                span, 0.35f, 0.94f
            };
        }
        MSC_DrawSweep(f, sections, rings, 5, MSC_HELIX, weight * (1.0f - strand * 0.18f), 0.10f);
    }
}

static void MSC_DrawDust(const MSC_Frame *f, float front, float width, float height,
                         float depth, float t, float weight)
{
    enum { rings = 8 };
    MSC_Vertex rows[2][MSC_SLICES + 1];
    unsigned char alpha = MSC_Pack(weight);
    if (!alpha) return;

    for (int j = 0; j <= rings; ++j) {
        float v = (float)j / rings;
        float roll = sinf(PI * v);
        float lift = height * (0.05f + roll * (1.0f - 0.48f * v));
        float z = front - depth * v;
        MSC_Vertex *row = rows[j & 1];
        for (int i = 0; i <= MSC_SLICES; ++i) {
            float u = (float)i / MSC_SLICES;
            float span = 2.0f * u - 1.0f;
            float fold = 0.68f * sinf(u * 19.0f + f->phase - 1.8f * v) +
                         0.32f * sinf(u * 39.0f + f->phase * 0.63f + 3.1f * v);
            float bend = span * span * (0.26f * f->length + depth * 0.18f);
            float y = lift * (1.0f + 0.20f * fold - 0.68f * span * span);
            row[i].pos = Vector3Add(f->origin, Vector3Add(
                Vector3Scale(f->forward, z - bend + height * fold * (0.10f + 0.13f * t)),
                Vector3Add(Vector3Scale(f->right, span * width * (0.88f + 0.24f * v)),
                           Vector3Scale(f->up, y))));
            row[i].normal = Vector3Normalize(Vector3Add(
                Vector3Scale(f->forward, cosf(PI * v) * 0.9f),
                Vector3Add(Vector3Scale(f->up, 0.43f + roll * 0.55f),
                           Vector3Scale(f->right, span * 0.25f))));
        }
        if (j > 0) {
            MSC_EmitStrip(rows[(j - 1) & 1], row, MSC_SLICES, MSC_DUST,
                          (float)(j - 1) / rings, v, alpha);
        }
    }
}

static void MSC_DrawStreaks(const MSC_Frame *f, float front, float t, unsigned int seed,
                            int count, float spread, float weight)
{
    for (int i = 0; i < count; ++i) {
        float jitter = EmissionSeed_Random01(&seed);
        float drift = EmissionSeed_Random01(&seed);
        float localT = (t - 0.06f - jitter * 0.19f) / 0.75f;
        unsigned char alpha = MSC_Pack(weight * MSC_Envelope(localT, 0.13f, 0.38f));
        if (!alpha) continue;

        float a = 2.0f * PI * ((float)i + jitter * 0.9f) / (float)count;
        Vector3 radial = Vector3Add(Vector3Scale(f->right, cosf(a)), Vector3Scale(f->up, sinf(a)));
        float r = spread * (0.12f + 0.74f * localT) * (0.46f + 0.62f * drift);
        float headZ = front - f->length * jitter * 0.33f;
        float trail = f->length * (0.10f + 0.21f * drift) * (1.0f - 0.55f * localT);
        Vector3 head = Vector3Add(f->origin, Vector3Add(Vector3Scale(f->forward, headZ),
                                                        Vector3Scale(radial, r)));
        Vector3 tail = Vector3Subtract(head, Vector3Add(Vector3Scale(f->forward, trail),
                                                        Vector3Scale(radial, r * 0.43f)));
        Vector3 tangent = Vector3CrossProduct(f->forward, radial);
        float width = f->radius * (0.021f + 0.022f * drift);
        for (int q = 0; q < 2; ++q) {
            Vector3 side = Vector3Scale(q == 0 ? tangent : radial, width);
            Vector3 normal = q == 0 ? radial : tangent;
            MSC_Vertex top[2] = {{Vector3Subtract(head, side), normal}, {Vector3Add(head, side), normal}};
            MSC_Vertex bottom[2] = {{Vector3Subtract(tail, side), normal}, {Vector3Add(tail, side), normal}};
            MSC_EmitStrip(top, bottom, 1, MSC_STREAK, 0.0f, 1.0f, alpha);
        }
    }
}

// Internal split: travelT drives front position + envelopes (fixed at 0.42 in
// cruise), animT drives looping flow (helix rotation, streak deaths, shader
// advection). Legacy callers pass travelT == animT == t01, byte-identical.
static void MSC_ComposeInternal(Vector3 origin, Vector3 dir, float travelT, float animT,
                                const VFX_MartialShockConeConfig *cfg, unsigned int seed)
{
    const VFX_MartialShockConeConfig *c = cfg ? cfg : &k_shockConePresets[VFX_SHOCKCONE_PRESSURE_FRONT];
    bool cruise = c->cruise;
    float intensity = c->intensity >= 0.05f ? Clamp(c->intensity, 0.05f, 2.2f) : 1.0f;
    MSC_InitShader();
    if (!MSC_HasShader()) return;

    MSC_Frame f = {
        .origin = origin, .forward = MSC_Axis(dir),
        .length = c->length >= 0.2f ? c->length : 2.2f,
        .radius = c->maxRadius >= 0.1f ? c->maxRadius : 0.85f,
        .phase = (float)(seed & 1023u) * (2.0f * PI / 1024.0f)
    };
    Vector3 ref = fabsf(f.forward.y) < 0.95f ? (Vector3){0, 1, 0} : (Vector3){1, 0, 0};
    f.right = Vector3Normalize(Vector3CrossProduct(ref, f.forward));
    f.up = Vector3CrossProduct(f.forward, f.right);
    float t = travelT;
    float speed = 1.0f - t;
    float travel = 1.0f - speed * speed * speed;
    float front = f.length * (0.24f + 0.76f * travel);
    float radius = f.radius * (0.34f + 0.66f * travel);
    float swirl = Clamp(c->swirl, 0.0f, 2.5f);

    // Body extinction and sparse emission resolve against the same HDR scene
    // in one premultiplied batch. Shared scene depth still occludes the wave.
    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDisableBackfaceCulling();
    SkillManager_BeginShader(s_shockConeShader.shader);
    MSC_SetUniforms(VFX_Material(c->material), t, f.phase, intensity, swirl,
                    cruise ? animT : t, cruise);
    rlSetTexture(0);
    rlBegin(RL_QUADS);

    switch (c->preset) {
        case VFX_SHOCKCONE_HELICAL_WAKE: {
            float twist = Lerp(0.48f, 1.38f, swirl / 2.5f);
            float wake = MSC_Envelope(t, 0.13f, 0.47f);
            MSC_DrawHelix(&f, front, front * (0.72f + 0.19f * t), radius,
                          cruise ? animT : t, twist, wake);
            if (c->showRings)
                MSC_DrawCollar(&f, front * 0.72f, radius * 0.72f, f.length * 0.10f, 0.69f,
                               0.45f * MSC_Envelope(t, 0.24f, 0.55f));
            break;
        }
        case VFX_SHOCKCONE_GROUND_BREAKER: {
            float lift = 0.33f * radius * (0.78f + 0.52f * t);
            MSC_DrawDust(&f, front, radius, lift, front * (0.55f + 0.22f * t), t,
                         MSC_Envelope(t, 0.15f, 0.54f));
            break;
        }
        case VFX_SHOCKCONE_TWIN_PULSE:
            // The follower is born late and accelerates from the same source.
            for (int pulse = c->showRings ? 1 : 0; pulse >= 0; --pulse) {
                float localT = (t - pulse * 0.25f) / (0.77f - pulse * 0.02f);
                float alpha = MSC_Envelope(localT, 0.12f, 0.46f) * (1.0f - pulse * 0.16f);
                if (alpha <= 0.0f) continue;
                float dist = localT * (2.0f - localT);
                MSC_DrawCollar(&f, f.length * (0.22f + 0.78f * dist),
                               f.radius * (0.40f + 0.64f * dist),
                               f.length * (0.11f + 0.10f * dist), 0.48f + 0.10f * dist, alpha);
            }
            break;
        case VFX_SHOCKCONE_NEEDLE_FRONT:
            MSC_DrawBow(&f, front, front * 0.78f, radius * 0.46f,
                        0.85f * MSC_Envelope(t, 0.09f, 0.21f), 0.025f);
            if (c->showStreaks) MSC_DrawStreaks(&f, front, cruise ? fmodf(animT, 1.0f) : t,
                                                seed, 13, radius * 1.25f, 0.96f);
            break;
        case VFX_SHOCKCONE_PRESSURE_FRONT:
        default:
            if (c->showRings)
                MSC_DrawCollar(&f, front * (0.68f - 0.20f * t), radius * (0.76f + 0.30f * t),
                               front * 0.25f, 0.68f, 0.27f * MSC_Envelope(t, 0.30f, 0.48f));
            MSC_DrawBow(&f, front, front * (0.66f + 0.15f * t), radius,
                        MSC_Envelope(t, 0.095f, 0.25f), 0.025f + 0.065f * t);
            if (c->showStreaks) MSC_DrawStreaks(&f, front * 0.88f, cruise ? fmodf(animT, 1.0f) : t,
                                                seed, 6, radius, 0.32f);
            break;
    }

    rlEnd();
    rlDrawRenderBatchActive();
    SkillManager_EndShader();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

void VFX_ComposeMartialShockConeEx(Vector3 origin, Vector3 dir, float t01,
                                   const VFX_MartialShockConeConfig *cfg, unsigned int seed)
{
    if (cfg && cfg->cruise) {
        // Held cone: t01 ignored, flow loops on the producer clock (one
        // legacy life every 0.9s so advection speeds match one-shots).
        MSC_ComposeInternal(origin, dir, 0.42f, s_shockConeAnimTime / 0.9f, cfg, seed);
        return;
    }
    if (!(t01 > 0.002f && t01 < 0.998f)) return;
    MSC_ComposeInternal(origin, dir, t01, t01, cfg, seed);
}

void VFX_ComposeMartialShockCone(Vector3 origin, Vector3 dir, VC_MaterialId mat,
                                 float length, float maxRadius, float t01)
{
    VFX_MartialShockConeConfig cfg = VFX_MartialShockCone_DefaultConfig();
    cfg.material = mat;
    cfg.length = length;
    cfg.maxRadius = maxRadius;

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

    Vector3 d = MSC_Axis(dir);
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
    return VFX_MartialShockCone_SpawnEx(origin, dir, &cfg, duration);
}

int VFX_MartialShockCone_SpawnCruise(Vector3 origin, Vector3 dir,
                                     const VFX_MartialShockConeConfig *cfg, float duration)
{
    VFX_MartialShockConeConfig c = cfg ? *cfg : VFX_MartialShockCone_DefaultConfig();
    c.cruise = true;
    return VFX_MartialShockCone_SpawnEx(origin, dir, &c, duration);
}

static VC_MartialShockConeInst *MSC_FindSlot(int handle)
{
    if (handle <= 0 || handle > VC_SHOCKCONE_MAX) return NULL;
    VC_MartialShockConeInst *inst = &s_shockCones[handle - 1];
    return inst->active ? inst : NULL;
}

void VFX_MartialShockCone_SetTransform(int handle, Vector3 origin, Vector3 dir)
{
    VC_MartialShockConeInst *inst = MSC_FindSlot(handle);
    if (!inst) return;
    inst->origin = origin;
    inst->dir = dir;
}

void VFX_MartialShockCone_Stop(int handle)
{
    VC_MartialShockConeInst *inst = MSC_FindSlot(handle);
    if (inst) inst->active = false;
}

static void VC_MartialShockCone_Update(float dt)
{
    if (dt > 0.0f && isfinite(dt)) s_shockConeAnimTime += dt;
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
        if (inst->cfg.cruise) {
            // Fade in over 0.15s, out over the last 0.30s; flow loops meanwhile.
            VFX_MartialShockConeConfig cfg = inst->cfg;
            float fadeIn = Clamp(inst->elapsed / 0.15f, 0.0f, 1.0f);
            float fadeOut = Clamp((inst->duration - inst->elapsed) / 0.30f, 0.0f, 1.0f);
            cfg.intensity *= fadeIn < fadeOut ? fadeIn : fadeOut;
            MSC_ComposeInternal(inst->origin, inst->dir, 0.42f,
                                inst->elapsed / 0.9f, &cfg, inst->seed);
            continue;
        }
        float t01 = Clamp(inst->elapsed / inst->duration, 0.0f, 1.0f);
        VFX_ComposeMartialShockConeEx(inst->origin, inst->dir, t01, &inst->cfg, inst->seed);
    }
}
