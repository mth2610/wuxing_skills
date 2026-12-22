#include "shockwave_profile.h"

#define SHOCKWAVE_POOL_MAX 24
#define SHOCKWAVE_NOISE_SIZE 512

typedef struct {
    int htmlStyle;
    Vector3 primary, highlight, shadow, carrier;
} ShockwaveStyle;

// Exact WebGL2 ShockwaveFX palettes for the 4 signature styles (Original Jade,
// Solar Fire/Hỏa hoàn, Thunder/Lôi chấn, Wind/Phong khí), plus tuned element
// variations for GOLD, BLOOD, and FROST when mat == VC_MAT_COUNT.
static const ShockwaveStyle k_shockwaveStyles[VFX_SHOCKWAVE_VARIANT_COUNT] = {
    [VFX_SHOCKWAVE_SWORD_QI] = {
        SW_STYLE_ORIGINAL,
        {0.052f, 0.890f, 0.730f}, {1.090f, 1.480f, 1.460f},
        {0.015f, 0.280f, 0.240f}, {0.040f, 0.360f, 0.320f}
    },
    [VFX_SHOCKWAVE_GOLD] = {
        SW_STYLE_FIRE,
        {1.950f, 0.860f, 0.100f}, {1.750f, 1.650f, 0.820f},
        {0.820f, 0.200f, 0.010f}, {0.480f, 0.260f, 0.040f}
    },
    [VFX_SHOCKWAVE_BLOOD] = {
        SW_STYLE_FIRE,
        {1.780f, 0.080f, 0.100f}, {1.850f, 0.750f, 0.500f},
        {0.620f, 0.010f, 0.030f}, {0.380f, 0.040f, 0.060f}
    },
    [VFX_SHOCKWAVE_FROST] = {
        SW_STYLE_ORIGINAL,
        {0.200f, 0.680f, 1.050f}, {1.050f, 1.420f, 1.560f},
        {0.030f, 0.220f, 0.520f}, {0.080f, 0.280f, 0.460f}
    },
    [VFX_SHOCKWAVE_THUNDER] = {
        SW_STYLE_THUNDER,
        {0.320f, 0.056f, 1.150f}, {1.260f, 0.810f, 1.720f},
        {0.140f, 0.020f, 0.480f}, {0.180f, 0.060f, 0.440f}
    },
    [VFX_SHOCKWAVE_EIGHT_WINDS] = {
        SW_STYLE_WIND,
        {0.380f, 0.620f, 0.880f}, {0.990f, 1.250f, 1.310f},
        {0.120f, 0.240f, 0.380f}, {0.140f, 0.260f, 0.380f}
    },
    [VFX_SHOCKWAVE_SOLAR_INFERNO] = {
        SW_STYLE_FIRE,
        {2.160f, 0.435f, 0.010f}, {1.810f, 2.210f, 0.760f},
        {1.140f, 0.038f, 0.001f}, {0.480f, 0.100f, 0.030f}
    },
};

static const char *k_shockwaveNames[VFX_SHOCKWAVE_VARIANT_COUNT] = {
    "NGUYEN BAN (JADE QI)", "KIM QUANG CHAN", "HUYET MA SAT",
    "HAN BANG CHAN", "LOI CHAN (THUNDER)", "PHONG KHI (WIND)",
    "HOA HOAN (SOLAR)"
};

static const char *const k_shockwaveShapeNames[VFX_SHOCKWAVE_SHAPE_COUNT] = {
    "RIDGED RING",
    "SPHERE SHELL",
    "FLAT RING",
    "CRESCENT ARC",
    "CYLINDER WALL",
    "SHOCK CONE"
};

static const char *const k_shockFrontShapeNames[VFX_SHOCK_FRONT_COUNT] = {
    "ROUND", "OCTAGON", "LOTUS8", "JAGGED"
};

static VFX_ShockwaveVariant Shockwave_ValidateVariant(VFX_ShockwaveVariant variant)
{
    return (unsigned int)variant < VFX_SHOCKWAVE_VARIANT_COUNT ? variant : VFX_SHOCKWAVE_GOLD;
}

static VFX_ShockwaveShape Shockwave_ValidateShape(VFX_ShockwaveShape shape)
{
    return (unsigned int)shape < VFX_SHOCKWAVE_SHAPE_COUNT ? shape : VFX_SHOCKWAVE_SHAPE_VOLUMETRIC;
}

static VFX_ShockwaveFrontShape Shockwave_ValidateFrontShape(VFX_ShockwaveFrontShape shape)
{
    return (unsigned int)shape < VFX_SHOCK_FRONT_COUNT ? shape : VFX_SHOCK_FRONT_ROUND;
}

static ShockwaveStyle Shockwave_GetStyle(VFX_ShockwaveVariant variant, VC_MaterialId mat)
{
    ShockwaveStyle style = k_shockwaveStyles[variant];
    if ((unsigned int)mat < VC_MAT_COUNT) {
        const VFX_ElementMaterial *material = VFX_Material(mat);
        Vector4 body = ColorNormalize(material->body);
        Vector4 glow = ColorNormalize(material->glow);
        Vector3 g = {glow.x, glow.y, glow.z};
        Vector3 b = {body.x, body.y, body.z};
        if (style.htmlStyle == SW_STYLE_FIRE) {
            style.primary = Vector3Scale(g, 1.45f);
            style.highlight = Vector3Scale(Vector3Lerp(g, (Vector3){1.0f, 0.98f, 0.85f}, 0.65f), 1.65f);
            style.shadow = Vector3Lerp(Vector3Scale(b, 0.72f), Vector3Scale(g, 0.95f), 0.35f);
        } else {
            style.primary = Vector3Scale(g, 1.15f);
            style.highlight = Vector3Scale(Vector3Lerp(g, (Vector3){1.0f, 1.0f, 1.0f}, 0.58f), 1.38f);
            style.shadow = Vector3Scale(b, 0.56f);
        }
        style.carrier = (Vector3){
            Clamp(b.x * 0.58f, 0.0f, 1.0f),
            Clamp(b.y * 0.58f, 0.0f, 1.0f),
            Clamp(b.z * 0.58f, 0.0f, 1.0f)
        };
    }
    return style;
}

static float Shockwave_Seed(Vector3 center, unsigned int seed)
{
    if (seed != 0u) return (float)(seed & 0xFFFFu) * (17.0f / 65536.0f);
    float phase = fmodf(center.x, 17.0f) * 13.7f +
                  fmodf(center.y, 17.0f) * 3.1f + fmodf(center.z, 17.0f) * 7.3f;
    return fmodf(fabsf(phase), 17.0f);
}

typedef struct {
    Shader shader;
    int mesh, style, grid;
    int clock, shape, rangeV, optics, echo;
    int primary, highlight, shadow, carrier;
    int axisX, axisY, axisZ;
} ShockwavePassShader;

static ShockwavePassShader s_shockwaveDisc;   // Single-pass sheet shader (name kept for VFX_Compose_GetShockwaveShader)
static Texture2D s_shockwaveNoiseTex;
static bool s_shockwaveNoiseTried;
static bool s_shockwaveTuningInit;
static float s_shockwaveBand = 1.0f;
static float s_shockwaveThickness = 1.0f;
static float s_shockwaveAlpha = 1.0f;
static float s_shockwaveAnimTime = 0.0f;

static void Shockwave_LoadPassShader(ShockwavePassShader *s, const char *vs, const char *fs)
{
    if (s->shader.id != 0) return;
    s->shader = ResourceManager_LoadShader(vs, fs);
    if (s->shader.id == 0 || s->shader.id == rlGetShaderIdDefault()) return;

    s->mesh      = GetShaderLocation(s->shader, "u_mesh");
    s->style     = GetShaderLocation(s->shader, "u_style");
    s->grid      = GetShaderLocation(s->shader, "u_grid");
    s->clock     = GetShaderLocation(s->shader, "u_clock");
    s->shape     = GetShaderLocation(s->shader, "u_shape");
    s->rangeV    = GetShaderLocation(s->shader, "u_rangeV");
    s->optics    = GetShaderLocation(s->shader, "u_optics");
    s->echo      = GetShaderLocation(s->shader, "u_echo");
    s->primary   = GetShaderLocation(s->shader, "u_primary");
    s->highlight = GetShaderLocation(s->shader, "u_highlight");
    s->shadow    = GetShaderLocation(s->shader, "u_shadow");
    s->carrier   = GetShaderLocation(s->shader, "u_carrier");
    s->axisX     = GetShaderLocation(s->shader, "u_axisX");
    s->axisY     = GetShaderLocation(s->shader, "u_axisY");
    s->axisZ     = GetShaderLocation(s->shader, "u_axisZ");
}

// Static scratch buffers keep core free of malloc/free.
static float s_swNoiseTile[SHOCKWAVE_NOISE_SIZE * SHOCKWAVE_NOISE_SIZE];
static float s_swNoiseAcc[SHOCKWAVE_NOISE_SIZE * SHOCKWAVE_NOISE_SIZE];
static unsigned char s_swNoiseBytes[SHOCKWAVE_NOISE_SIZE * SHOCKWAVE_NOISE_SIZE * 4];

static float Shockwave_NoiseRand(unsigned int *state)
{
    *state = (*state) * 1664525u + 1013904223u;
    return (float)(*state) * (1.0f / 4294967296.0f);
}

static void Shockwave_InitNoiseTex(void)
{
    if (s_shockwaveNoiseTried) return;
    s_shockwaveNoiseTried = true;

    const int N = SHOCKWAVE_NOISE_SIZE;
    unsigned int rng = 782631u;
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < N * N; ++i) s_swNoiseAcc[i] = 0.0f;
        int baseSize = 8 << c;
        for (int size = baseSize, oct = 0; size <= N; size *= 2, ++oct) {
            float gain = 0.49f * powf(0.68f, (float)oct);
            int count = size * size;
            for (int j = 0; j < count; ++j)
                s_swNoiseTile[j] = gain * (Shockwave_NoiseRand(&rng) - 0.5f);

            if (size == N) {
                for (int j = 0; j < count; ++j) s_swNoiseAcc[j] += s_swNoiseTile[j];
                continue;
            }
            float scale = (float)size / (float)N;
            int mask = size - 1;
            for (int y = 0; y < N; ++y) {
                float fy = (float)y * scale;
                int yi = (int)fy;
                fy -= (float)yi;
                fy *= fy * (3.0f - 2.0f * fy);
                int r = (yi & mask) * size;
                int s = ((yi + 1) & mask) * size;
                int rowOut = y * N;
                for (int x = 0; x < N; ++x) {
                    float fx = (float)x * scale;
                    int xi = (int)fx;
                    int xj = (xi + 1) & mask;
                    fx -= (float)xi;
                    fx *= fx * (3.0f - 2.0f * fx);
                    float a = s_swNoiseTile[r + xi] + (s_swNoiseTile[r + xj] - s_swNoiseTile[r + xi]) * fx;
                    float b = s_swNoiseTile[s + xi] + (s_swNoiseTile[s + xj] - s_swNoiseTile[s + xi]) * fx;
                    s_swNoiseAcc[rowOut + x] += a + (b - a) * fy;
                }
            }
        }
        for (int i = 0; i < N * N; ++i) {
            int val = (int)(127.0f + s_swNoiseAcc[i] * 287.0f);
            if (val < 0) val = 0;
            if (val > 255) val = 255;
            s_swNoiseBytes[i * 4 + c] = (unsigned char)val;
        }
    }

    Image img = {
        .data = s_swNoiseBytes,
        .width = N,
        .height = N,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
    };
    s_shockwaveNoiseTex = LoadTextureFromImage(img);
    if (s_shockwaveNoiseTex.id != 0) {
        GenTextureMipmaps(&s_shockwaveNoiseTex);
        SetTextureWrap(s_shockwaveNoiseTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(s_shockwaveNoiseTex, TEXTURE_FILTER_TRILINEAR);
    }
}

static void Shockwave_InitShader(void)
{
    Shockwave_InitNoiseTex();
    Shockwave_LoadPassShader(&s_shockwaveDisc, "core/shaders/shockwave_sheet.vs",
                             "core/shaders/shockwave_sheet.fs");
}

static Texture2D Shockwave_GetNoiseTex(void)
{
    Shockwave_InitNoiseTex();
    return s_shockwaveNoiseTex;
}

VFX_ShockwaveDesc VFX_Shockwave_DefaultDesc(VFX_ShockwaveVariant variant)
{
    return (VFX_ShockwaveDesc){
        .shape = VFX_SHOCKWAVE_SHAPE_VOLUMETRIC,
        .variant = Shockwave_ValidateVariant(variant),
        .intensity = 1.0f,
        .thickness = 1.0f,
        .bloomBoost = 1.45f,
        .arcSpan = 2.0f * PI,
        .arcForward = {0.0f, 0.0f, 1.0f},
        .frontShape = VFX_SHOCK_FRONT_ROUND,
        .echoExtra = 0,
        .anticipationSec = 0.0f,
        .crackReveal = false,
        .width = 0.0f,
        .height = 0.0f,
        .crest = 0.75f,
        .tip = 0.12f,
        .polarDeg = 180.0f,
        .noDistortion = false,
        .showCollar = false,
        .twinPulse = false,
        .cruise = false,
        .flowTime = 0.0f,
        .swirl = 1.0f,
        .lod = 0,
        .wireframe = false,
    };
}

const char *VFX_ShockwaveVariant_Name(VFX_ShockwaveVariant variant)
{
    return k_shockwaveNames[Shockwave_ValidateVariant(variant)];
}

const char *VFX_ShockwaveShape_Name(VFX_ShockwaveShape shape)
{
    return k_shockwaveShapeNames[Shockwave_ValidateShape(shape)];
}

int VFX_Shockwave_GetParams(VFX_ShockwaveDesc *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Shape", .group = "Shockwave", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->shape, .enumNames = k_shockwaveShapeNames,
        .enumCount = VFX_SHOCKWAVE_SHAPE_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCKWAVE_SHAPE_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Shockwave", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->variant, .enumNames = k_shockwaveNames,
        .enumCount = VFX_SHOCKWAVE_VARIANT_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCKWAVE_VARIANT_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->intensity, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Thickness", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->thickness, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Bloom Boost", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->bloomBoost, .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.15f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Arc Span", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->arcSpan, .minFloat = 0.5f, .maxFloat = 2.0f * PI, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Polar Deg", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->polarDeg, .minFloat = 30.0f, .maxFloat = 180.0f, .stepFloat = 10.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Width (0=def)", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->width, .minFloat = 0.0f, .maxFloat = 0.95f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Height (0=def)", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->height, .minFloat = 0.0f, .maxFloat = 3.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Crest", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->crest, .minFloat = 0.1f, .maxFloat = 0.95f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Cone Tip", .group = "Shape", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->tip, .minFloat = 0.02f, .maxFloat = 0.70f, .stepFloat = 0.02f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Front Shape", .group = "Shape", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->frontShape, .enumNames = k_shockFrontShapeNames,
        .enumCount = VFX_SHOCK_FRONT_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCK_FRONT_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Inward", .group = "Motion", .type = VFX_PARAM_BOOL, .valPtr = &cfg->inward
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Cruise", .group = "Motion", .type = VFX_PARAM_BOOL, .valPtr = &cfg->cruise
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Swirl", .group = "Motion", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->swirl, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Extra Echoes", .group = "Layers", .type = VFX_PARAM_INT,
        .valPtr = &cfg->echoExtra, .minInt = 0, .maxInt = 2, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Cone Collar", .group = "Layers", .type = VFX_PARAM_BOOL, .valPtr = &cfg->showCollar
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Twin Pulse", .group = "Layers", .type = VFX_PARAM_BOOL, .valPtr = &cfg->twinPulse
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Wireframe", .group = "Debug", .type = VFX_PARAM_BOOL, .valPtr = &cfg->wireframe
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Anticipation s (spawn)", .group = "Spawn", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->anticipationSec, .minFloat = 0.0f, .maxFloat = 2.0f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Crack Reveal (spawn)", .group = "Spawn", .type = VFX_PARAM_BOOL, .valPtr = &cfg->crackReveal
    };
    return n;
}

typedef struct {
    Vector3 axisX, axisY, axisZ;
} ShockwaveFrame;

static bool Shockwave_FinitePosition(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Vector3 Shockwave_Unit(Vector3 v, Vector3 fallback)
{
    float scale = fmaxf(fabsf(v.x), fmaxf(fabsf(v.y), fabsf(v.z)));
    if (!Shockwave_FinitePosition(v) || scale < 1e-6f) return fallback;
    return Vector3Normalize(Vector3Scale(v, 1.0f / scale));
}

static ShockwaveFrame Shockwave_MakeFrame(Vector3 normal, Vector3 forward, int htmlMesh)
{
    ShockwaveFrame f;
    if (htmlMesh == SW_HTML_MESH_CONE) {
        // Local +X is the cone's travel direction (matches ShockwaveFX WebGL2).
        f.axisX = Shockwave_Unit(forward, (Vector3){0.0f, 0.0f, 1.0f});
        Vector3 refUp = Shockwave_Unit(normal, (Vector3){0.0f, 1.0f, 0.0f});
        if (fabsf(Vector3DotProduct(f.axisX, refUp)) > 0.94f)
            refUp = fabsf(f.axisX.y) < 0.90f ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
        f.axisZ = Shockwave_Unit(Vector3CrossProduct(f.axisX, refUp), (Vector3){1.0f, 0.0f, 0.0f});
        f.axisY = Vector3CrossProduct(f.axisZ, f.axisX);
        return f;
    }
    // Local +Y is up/normal; local +Z is forward (Crescent arcs face +Z).
    f.axisY = Shockwave_Unit(normal, (Vector3){0.0f, 1.0f, 0.0f});
    if (htmlMesh != SW_HTML_MESH_SPHERE && f.axisY.y < -0.7f) f.axisY = Vector3Negate(f.axisY);
    Vector3 a, b;
    VC_PlaneFrame(f.axisY, &a, &b);
    Vector3 fwd = Shockwave_Unit(forward, a);
    fwd = Vector3Subtract(fwd, Vector3Scale(f.axisY, Vector3DotProduct(fwd, f.axisY)));
    f.axisZ = Shockwave_Unit(fwd, a);
    f.axisX = Vector3CrossProduct(f.axisY, f.axisZ);
    return f;
}

static Vector3 Shockwave_LocalToWorld(const ShockwaveFrame *f, float px, float py, float pz)
{
    return (Vector3){
        f->axisX.x * px + f->axisY.x * py + f->axisZ.x * pz,
        f->axisX.y * px + f->axisY.y * py + f->axisZ.y * pz,
        f->axisX.z * px + f->axisY.z * py + f->axisZ.z * pz
    };
}

static float Shockwave_TerrainWeight(Vector3 center, Vector3 normal, float radius)
{
    if (normal.y <= 0.72f) return 0.0f;
    float ground = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    if (!isfinite(ground) || ground < -1000.0f) return 0.0f;
    float clearance = fabsf(center.y - ground);
    return SmoothStep01((normal.y - 0.72f) / 0.25f) *
           (1.0f - SmoothStep01(clearance / Clamp(radius * 0.24f, 0.25f, 0.65f)));
}

static float Shockwave_PositiveControl(float value, float fallback, float low, float high)
{
    return isfinite(value) && value > 0.0f ? Clamp(value, low, high) : fallback;
}

static void Shockwave_SetCommonUniforms(const ShockwavePassShader *s, int htmlMesh, int style,
                                        float flowSec, float q, float curR, float power,
                                        float width, float height, float crest, float tip,
                                        float arcRad, float polarRad, float distort,
                                        float wireframe, float bloom, float swirlMul,
                                        const Vector4 *echoVec, const ShockwaveStyle *st,
                                        const ShockwaveFrame *f, float gridX, float gridY)
{
    float clockV[4]  = {flowSec, q, curR, power};
    float shapeV[4]  = {width, height, crest, tip};
    float rangeV[4]  = {arcRad, polarRad, distort, wireframe};
    float opticsV[4] = {bloom, 1.0f, swirlMul, 0.0f};
    float gridV[2]   = {gridX, gridY};
    if (s->mesh >= 0)      SetShaderValue(s->shader, s->mesh, &htmlMesh, SHADER_UNIFORM_INT);
    if (s->style >= 0)     SetShaderValue(s->shader, s->style, &style, SHADER_UNIFORM_INT);
    if (s->grid >= 0)      SetShaderValue(s->shader, s->grid, gridV, SHADER_UNIFORM_VEC2);
    if (s->clock >= 0)     SetShaderValue(s->shader, s->clock, clockV, SHADER_UNIFORM_VEC4);
    if (s->shape >= 0)     SetShaderValue(s->shader, s->shape, shapeV, SHADER_UNIFORM_VEC4);
    if (s->rangeV >= 0)    SetShaderValue(s->shader, s->rangeV, rangeV, SHADER_UNIFORM_VEC4);
    if (s->optics >= 0)    SetShaderValue(s->shader, s->optics, opticsV, SHADER_UNIFORM_VEC4);
    if (s->echo >= 0 && echoVec)
        SetShaderValue(s->shader, s->echo, echoVec, SHADER_UNIFORM_VEC4);
    if (s->primary >= 0)   SetShaderValue(s->shader, s->primary, &st->primary, SHADER_UNIFORM_VEC3);
    if (s->highlight >= 0) SetShaderValue(s->shader, s->highlight, &st->highlight, SHADER_UNIFORM_VEC3);
    if (s->shadow >= 0)    SetShaderValue(s->shader, s->shadow, &st->shadow, SHADER_UNIFORM_VEC3);
    if (s->carrier >= 0)   SetShaderValue(s->shader, s->carrier, &st->carrier, SHADER_UNIFORM_VEC3);
    if (s->axisX >= 0)     SetShaderValue(s->shader, s->axisX, &f->axisX, SHADER_UNIFORM_VEC3);
    if (s->axisY >= 0)     SetShaderValue(s->shader, s->axisY, &f->axisY, SHADER_UNIFORM_VEC3);
    if (s->axisZ >= 0)     SetShaderValue(s->shader, s->axisZ, &f->axisZ, SHADER_UNIFORM_VEC3);
}

static void Shockwave_DisplacePoint(int htmlMesh, int style, float a, float v,
                                    float flowSec, float distort, float arcRad,
                                    float *px, float *py, float *pz)
{
    if (distort <= 0.0f) return;
    if (htmlMesh == SW_HTML_MESH_SPHERE) {
        float k = Shockwave_Rumble(*px, *py, *pz, flowSec);
        float f = Shockwave_Rumble(*px * 2.38f, *py * 2.38f, *pz * 2.38f, flowSec);
        float h = (style == SW_STYLE_ORIGINAL) ? (0.017f * k)
                : (style == SW_STYLE_FIRE)     ? (0.046f * k + 0.031f * f)
                : (style == SW_STYLE_THUNDER)  ? (0.021f * f)
                                               : (0.007f * k);
        float mul = 1.0f + h * distort;
        *px *= mul;
        *py *= mul;
        *pz *= mul;
        return;
    }
    float w = Shockwave_Wriggle(a, flowSec, style);
    float k = Shockwave_Wriggle(a * 2.0f + 0.71f, flowSec, style);
    float h = (style == SW_STYLE_ORIGINAL) ? (0.026f * w)
            : (style == SW_STYLE_FIRE)     ? (0.066f * w + 0.036f * k)
            : (style == SW_STYLE_THUNDER)  ? (0.041f * k + 0.032f * w)
                                           : (0.012f * w);
    if (htmlMesh == SW_HTML_MESH_CRESCENT) h *= Shockwave_TipFactor(a, arcRad) * 0.64f;
    if (htmlMesh == SW_HTML_MESH_CONE) {
        float mul = 1.0f + h * distort;
        *py *= mul;
        *pz *= mul;
        *px += v * h * distort;
    } else {
        float mul = 1.0f + h * distort;
        *px *= mul;
        *pz *= mul;
        if (htmlMesh != SW_HTML_MESH_FLAT)
            *py += h * distort * (htmlMesh == SW_HTML_MESH_CYLINDER ? 0.84f : 1.2f);
    }
}

typedef struct {
    Vector3 worldPos;
    Vector3 unitDir;
    float u, v;
} ShockwaveSheetVert;

#define SW_MAX_GRID_X 128

static void Shockwave_DrawSheetPass(Vector3 center, const ShockwaveFrame *f,
                                    int htmlMesh, int style, float flowSec, float q,
                                    float curR, float power, float width, float height,
                                    float crest, float tip, float arcRad, float polarRad,
                                    float distort, float seed, VFX_ShockwaveFrontShape frontShape,
                                    float bloom, float swirlMul, const Vector4 *echoVec,
                                    const ShockwaveStyle *st, int gridX, int gridY,
                                    bool wireframe, float terrainWeight)
{
    if (s_shockwaveDisc.shader.id == 0 || s_shockwaveDisc.shader.id == rlGetShaderIdDefault())
        return;
    if (gridX > SW_MAX_GRID_X) gridX = SW_MAX_GRID_X;
    if (gridX < 8) gridX = 8;
    if (gridY < 1) gridY = 1;

    static ShockwaveSheetVert rows[2][SW_MAX_GRID_X + 1];
    float shapeMul[SW_MAX_GRID_X + 1];
    bool useFrontShape = (frontShape != VFX_SHOCK_FRONT_ROUND) &&
                         (htmlMesh != SW_HTML_MESH_SPHERE && htmlMesh != SW_HTML_MESH_CONE);
    for (int i = 0; i <= gridX; ++i) {
        float u = (float)i / (float)gridX;
        float a = (u - 0.5f) * arcRad;
        shapeMul[i] = useFrontShape ? Shockwave_FrontShapeMul((int)frontShape, a, seed, q) : 1.0f;
    }

    SkillManager_BeginShader(s_shockwaveDisc.shader);
    Shockwave_SetCommonUniforms(&s_shockwaveDisc, htmlMesh, style, flowSec, q, curR, power,
                                width, height, crest, tip, arcRad, polarRad, distort,
                                wireframe ? 1.0f : 0.0f, bloom, swirlMul, echoVec, st, f,
                                (float)gridX, (float)gridY);
    rlSetTexture(s_shockwaveNoiseTex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);

    for (int j = 0; j <= gridY; ++j) {
        float v = (float)j / (float)gridY;
        ShockwaveSheetVert *row = rows[j & 1];
        for (int i = 0; i <= gridX; ++i) {
            float u = (float)i / (float)gridX;
            float a = (u - 0.5f) * arcRad;
            float ux, uy, uz;
            Shockwave_PointOn(htmlMesh, a, v, width, height, crest, tip,
                              arcRad, polarRad, &ux, &uy, &uz);
            float px = ux, py = uy, pz = uz;
            Shockwave_DisplacePoint(htmlMesh, style, a, v, flowSec, distort, arcRad,
                                    &px, &py, &pz);
            if (useFrontShape) {
                px *= shapeMul[i];
                pz *= shapeMul[i];
            }
            Vector3 world = Vector3Add(center, Shockwave_LocalToWorld(f, px * curR, py * curR, pz * curR));
            if (terrainWeight > 0.0f &&
                (htmlMesh == SW_HTML_MESH_FLAT || htmlMesh == SW_HTML_MESH_RIDGED ||
                 htmlMesh == SW_HTML_MESH_CRESCENT)) {
                float ground = VFX_GroundHeightFromMap(world.x, world.z, NULL);
                if (isfinite(ground) && ground >= -1000.0f) {
                    world.y += terrainWeight * (ground + 0.032f + py * curR - world.y);
                }
            }
            row[i] = (ShockwaveSheetVert){world, {ux, uy, uz}, u, v};
        }
        if (j > 0) {
            const ShockwaveSheetVert *prev = rows[(j - 1) & 1];
            rlCheckRenderBatchLimit(gridX * 4);
            for (int i = 0; i < gridX; ++i) {
                const ShockwaveSheetVert *v0 = &prev[i];
                const ShockwaveSheetVert *v1 = &prev[i + 1];
                const ShockwaveSheetVert *v2 = &row[i + 1];
                const ShockwaveSheetVert *v3 = &row[i];
                rlNormal3f(v0->unitDir.x, v0->unitDir.y, v0->unitDir.z);
                rlTexCoord2f(v0->u, v0->v);
                rlVertex3f(v0->worldPos.x, v0->worldPos.y, v0->worldPos.z);

                rlNormal3f(v1->unitDir.x, v1->unitDir.y, v1->unitDir.z);
                rlTexCoord2f(v1->u, v1->v);
                rlVertex3f(v1->worldPos.x, v1->worldPos.y, v1->worldPos.z);

                rlNormal3f(v2->unitDir.x, v2->unitDir.y, v2->unitDir.z);
                rlTexCoord2f(v2->u, v2->v);
                rlVertex3f(v2->worldPos.x, v2->worldPos.y, v2->worldPos.z);

                rlNormal3f(v3->unitDir.x, v3->unitDir.y, v3->unitDir.z);
                rlTexCoord2f(v3->u, v3->v);
                rlVertex3f(v3->worldPos.x, v3->worldPos.y, v3->worldPos.z);
            }
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();
    rlSetTexture(0);
    SkillManager_EndShader();
}

static void Shockwave_RenderOne(Vector3 center, Vector3 normal, VC_MaterialId mat,
                                float radius, float t01, const VFX_ShockwaveDesc *d)
{
    VFX_ShockwaveShape shape = Shockwave_ValidateShape(d->shape);
    VFX_ShockwaveVariant variant = Shockwave_ValidateVariant(d->variant);
    VFX_ShockwaveFrontShape frontShape = Shockwave_ValidateFrontShape(d->frontShape);
    int htmlMesh = Shockwave_ToHtmlMesh((int)shape);
    ShockwaveStyle st = Shockwave_GetStyle(variant, mat);
    int style = st.htmlStyle;

    float alpha = isfinite(s_shockwaveAlpha) ? Clamp(s_shockwaveAlpha, 0.0f, 3.0f) : 1.0f;
    float q = d->cruise ? Shockwave_StylePeak(style) : Clamp(t01, 0.001f, 0.999f);
    float env = d->cruise ? 1.0f : Shockwave_IntensityEnv(q);
    float intensity = Shockwave_PositiveControl(d->intensity, 1.0f, 0.01f, 3.0f);
    float power = env * Shockwave_StylePower(style) * intensity * alpha;
    if (power < 0.001f) return;

    float easeR = Shockwave_RadiusEase(q, style);
    float curR = radius * (d->inward ? (1.0f - easeR) : easeR);
    if (curR < 0.001f) return;

    float defW, defH;
    Shockwave_HtmlMeshDefaults(htmlMesh, &defW, &defH);
    float thickness = Shockwave_PositiveControl(d->thickness, 1.0f, 0.15f, 3.0f) *
                      Shockwave_PositiveControl(s_shockwaveThickness, 1.0f, 0.15f, 2.0f);
    float band = Shockwave_PositiveControl(s_shockwaveBand, 1.0f, 0.15f, 2.0f);
    float widthBase = (d->width > 0.0f && isfinite(d->width)) ? d->width : defW;
    float width = Shockwave_Clamp(widthBase * Clamp(sqrtf(thickness) * band, 0.35f, 2.2f), 0.01f, 1.0f);
    float height = (d->height > 0.0f && isfinite(d->height)) ? d->height : defH;
    float crest = (d->crest > 0.0f && isfinite(d->crest)) ? Shockwave_Clamp(d->crest, 0.05f, 0.95f) : 0.75f;
    float tip = (d->tip > 0.0f && isfinite(d->tip)) ? Shockwave_Clamp(d->tip, 0.01f, 0.78f) : 0.12f;
    float polarDeg = (d->polarDeg > 0.0f && isfinite(d->polarDeg)) ? Shockwave_Clamp(d->polarDeg, 1.0f, 180.0f) : 180.0f;
    float polarRad = polarDeg * (PI / 180.0f);
    float arcRad;
    if (htmlMesh == SW_HTML_MESH_CRESCENT) {
        arcRad = (d->arcSpan > 0.01f && isfinite(d->arcSpan) && d->arcSpan < 2.0f * PI - 0.01f)
               ? Shockwave_Clamp(d->arcSpan, 0.05f, 2.0f * PI) : PI;
    } else if (htmlMesh == SW_HTML_MESH_SPHERE) {
        arcRad = (d->arcSpan > 0.01f && isfinite(d->arcSpan))
               ? Shockwave_Clamp(d->arcSpan, 0.05f, 2.0f * PI) : (2.0f * PI);
    } else {
        arcRad = 2.0f * PI;
    }

    float seed = Shockwave_Seed(center, d->seed);
    float flowSec = d->cruise
                  ? ((d->flowTime > 0.0f && isfinite(d->flowTime)) ? d->flowTime : s_shockwaveAnimTime)
                  : (q * Shockwave_StyleDuration(style) + seed * 0.07f);
    if (d->inward && !d->cruise) flowSec = -flowSec;

    float distort = d->noDistortion ? 0.0f : 1.0f;
    float bloom = isfinite(d->bloomBoost) && d->bloomBoost >= 0.0f ? fminf(d->bloomBoost, 4.0f) : 1.45f;
    float swirlMul = (d->swirl > 0.0f && isfinite(d->swirl)) ? Clamp(d->swirl, 0.1f, 4.0f) : 1.0f;
    int echoExtra = Clamp(d->echoExtra, 0, 2);
    Vector4 echoVec = {
        0.16f + 0.18f * q, echoExtra >= 1 ? 0.85f : 0.0f,
        0.30f + 0.24f * q, echoExtra >= 2 ? 0.60f : 0.0f
    };

    int lod;
    if (d->lod >= 1 && d->lod <= 3) {
        lod = d->lod - 1;
    } else {
        int quality = GfxQuality_Get();
        lod = quality >= GFX_HIGH ? 2 : (quality >= GFX_MED ? 1 : 0);
    }
    static const int kGridX[3][SW_HTML_MESH_COUNT] = {
        { 64,  64, 48,  64, 48, 48 },
        { 96,  96, 72,  96, 72, 72 },
        {128, 128, 96, 128, 96, 96 }
    };
    static const int kGridY[3][SW_HTML_MESH_COUNT] = {
        { 1, 4, 4,  6, 20,  6 },
        { 1, 6, 6, 10, 28, 10 },
        { 1, 8, 8, 12, 36, 12 }
    };

    ShockwaveFrame frame = Shockwave_MakeFrame(normal, d->arcForward, htmlMesh);
    float terrainWeight = Shockwave_TerrainWeight(center, frame.axisY, radius);

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDisableBackfaceCulling();

    Shockwave_DrawSheetPass(center, &frame, htmlMesh, style, flowSec, q, curR, power,
                            width, height, crest, tip, arcRad, polarRad, distort,
                            seed, frontShape, bloom, swirlMul, &echoVec, &st,
                            kGridX[lod][htmlMesh], kGridY[lod][htmlMesh],
                            d->wireframe, terrainWeight);

    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

void VFX_ComposeShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                            float radius, float t01, const VFX_ShockwaveDesc *desc)
{
    if (!Shockwave_FinitePosition(center)) return;
    VFX_ShockwaveDesc d = desc ? *desc : VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    if (!d.cruise && !(t01 > 0.0f && t01 < 1.0f)) return;
    radius = Shockwave_PositiveControl(radius, 3.0f, 0.001f, 10000.0f);

    if (!s_shockwaveTuningInit) {
        Tuning_RegisterFloat("shock_band", &s_shockwaveBand, 1.0f);
        Tuning_RegisterFloat("shock_thick", &s_shockwaveThickness, 1.0f);
        Tuning_RegisterFloat("shock_alpha", &s_shockwaveAlpha, 1.0f);
        s_shockwaveTuningInit = true;
    }
    Shockwave_InitShader();
    if (s_shockwaveNoiseTex.id == 0 ||
        s_shockwaveDisc.shader.id == 0 || s_shockwaveDisc.shader.id == rlGetShaderIdDefault())
        return;

    VFX_ShockwaveDesc mainDesc = d;
    mainDesc.showCollar = false;
    mainDesc.twinPulse = false;
    Shockwave_RenderOne(center, normal, mat, radius, t01, &mainDesc);

    // Unified MartialShockCone layers: optional secondary collar and twin pulse.
    if (d.showCollar && d.shape == VFX_SHOCKWAVE_SHAPE_CONE) {
        ShockwaveFrame f = Shockwave_MakeFrame(normal, d.arcForward, SW_HTML_MESH_CONE);
        float q = d.cruise ? Shockwave_StylePeak(k_shockwaveStyles[Shockwave_ValidateVariant(d.variant)].htmlStyle) : t01;
        float defW, defH;
        Shockwave_HtmlMeshDefaults(SW_HTML_MESH_CONE, &defW, &defH);
        float h = (d.height > 0.0f && isfinite(d.height)) ? d.height : defH;
        float backOffset = radius * h * (0.40f + 0.16f * q);
        Vector3 collarPos = Vector3Add(center, Vector3Scale(f.axisX, backOffset));
        VFX_ShockwaveDesc collar = mainDesc;
        collar.shape = VFX_SHOCKWAVE_SHAPE_CYLINDER;
        collar.height = 0.28f;
        collar.width = 0.34f;
        collar.intensity *= 0.62f;
        collar.seed = d.seed ^ 0x9E3779B9u;
        Shockwave_RenderOne(collarPos, f.axisX, mat, radius * 0.72f, t01, &collar);
    }

    if (d.twinPulse && !d.cruise) {
        float tFollow = (t01 - 0.25f) / 0.75f;
        if (tFollow > 0.001f && tFollow < 0.999f) {
            VFX_ShockwaveDesc follow = mainDesc;
            follow.intensity *= 0.84f;
            follow.seed = d.seed ^ 0x85EBCA6Bu;
            Shockwave_RenderOne(center, normal, mat, radius * 0.92f, tFollow, &follow);
        }
    }
}

void VFX_ComposeShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float t01)
{
    VFX_ComposeShockwaveEx(center, normal, mat, radius, t01, NULL);
}

VFX_ShockwaveSphereDesc VFX_ShockwaveSphere_DefaultDesc(VFX_ShockwaveVariant variant)
{
    return (VFX_ShockwaveSphereDesc){
        .variant = Shockwave_ValidateVariant(variant),
        .intensity = 1.0f,
        .bloomBoost = 1.45f
    };
}

int VFX_ShockwaveSphere_GetParams(VFX_ShockwaveSphereDesc *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Shockwave Sphere", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->variant, .enumNames = k_shockwaveNames,
        .enumCount = VFX_SHOCKWAVE_VARIANT_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCKWAVE_VARIANT_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Shockwave Sphere", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->intensity, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Bloom Boost", .group = "Shockwave Sphere", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->bloomBoost, .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.15f
    };
    return n;
}

void VFX_ComposeShockwaveSphereEx(Vector3 center, VC_MaterialId mat, float radius, float t01,
                                  const VFX_ShockwaveSphereDesc *desc)
{
    VFX_ShockwaveDesc full = VFX_Shockwave_DefaultDesc(desc ? desc->variant : VFX_SHOCKWAVE_SWORD_QI);
    full.shape = VFX_SHOCKWAVE_SHAPE_SPHERE;
    if (desc) {
        full.intensity = desc->intensity > 0.01f ? desc->intensity : 1.0f;
        full.bloomBoost = desc->bloomBoost >= 0.0f ? desc->bloomBoost : 1.45f;
        full.seed = desc->seed;
    }
    VFX_ComposeShockwaveEx(center, (Vector3){0.0f, 1.0f, 0.0f}, mat, radius, t01, &full);
}

void VFX_ComposeShockwaveSphere(Vector3 center, VC_MaterialId mat, float radius, float t01)
{
    VFX_ComposeShockwaveSphereEx(center, mat, radius, t01, NULL);
}

typedef struct {
    bool active;
    Vector3 center, normal;
    VC_MaterialId mat;
    float radius, elapsed, duration;
    VFX_ShockwaveDesc desc;
    float anticipation;
    bool crackSpawned;
} ShockwaveSlot;

static ShockwaveSlot s_shockwavePool[SHOCKWAVE_POOL_MAX];
static unsigned int s_shockwaveSeedSalt = 1u;

static void Shockwave_SetPoolTransform(int handle, Vector3 center, Vector3 forward)
{
    if (handle <= 0 || handle > SHOCKWAVE_POOL_MAX) return;
    ShockwaveSlot *wave = &s_shockwavePool[handle - 1];
    if (!wave->active || !Shockwave_FinitePosition(center)) return;
    wave->center = center;
    if (Vector3LengthSqr(forward) > 1e-6f) {
        wave->desc.arcForward = Vector3Normalize(forward);
    }
}

static void Shockwave_StopPool(int handle)
{
    if (handle <= 0 || handle > SHOCKWAVE_POOL_MAX) return;
    s_shockwavePool[handle - 1].active = false;
}

int VFX_SpawnShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                         float radius, float duration, const VFX_ShockwaveDesc *desc)
{
    if (!Shockwave_FinitePosition(center)) return 0;
    int slot = 0;
    float maxProgress = -1.0f;
    for (int i = 0; i < SHOCKWAVE_POOL_MAX; ++i) {
        const ShockwaveSlot *candidate = &s_shockwavePool[i];
        if (!candidate->active) {
            slot = i;
            break;
        }
        float total = candidate->duration + candidate->anticipation;
        float progress = total > 0.0f ? candidate->elapsed / total : 1.0f;
        if (progress > maxProgress) {
            maxProgress = progress;
            slot = i;
        }
    }
    VFX_ShockwaveDesc d = desc ? *desc : VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    if (d.seed == 0) {
        unsigned int posHash = (unsigned int)(Shockwave_Seed(center, 0u) * 65536.0f);
        d.seed = (posHash + s_shockwaveSeedSalt++ * 2654435761u) | 1u;
    }
    float antic = (!d.inward && !d.cruise && isfinite(d.anticipationSec))
                ? Clamp(d.anticipationSec, 0.0f, 2.0f) : 0.0f;
    s_shockwavePool[slot] = (ShockwaveSlot){
        .active = true, .center = center, .normal = normal, .mat = mat,
        .radius = isfinite(radius) && radius > 0.0f ? radius : 1.2f,
        .duration = isfinite(duration) && duration > 0.0f ? duration : 0.35f,
        .desc = d, .anticipation = antic, .crackSpawned = false
    };
    return slot + 1;
}

int VFX_SpawnShockwave(Vector3 center, Vector3 normal, VC_MaterialId mat,
                       float radius, float duration)
{
    return VFX_SpawnShockwaveEx(center, normal, mat, radius, duration, NULL);
}

static void Shockwave_SpawnCrackReveal(const ShockwaveSlot *wave)
{
    VFX_EarthCrackConfig cfg = VFX_EarthCrack_DefaultConfig();
    ShockwaveStyle style = Shockwave_GetStyle(wave->desc.variant, wave->mat);
    cfg.length = wave->radius * 1.02f;
    cfg.spreadDuration = fmaxf(wave->duration * 0.85f, 0.06f);
    cfg.holdDuration = 0.0f;
    cfg.fadeDuration = fmaxf(wave->duration * 0.70f, 0.06f);
    cfg.seed = (int)(wave->desc.seed & 0x7FFFFFFFu);
    cfg.veinGlowIntensity = 1.35f;
    cfg.glowColor = (Color){Clamp(style.highlight.x, 0.0f, 1.0f),
                            Clamp(style.highlight.y, 0.0f, 1.0f),
                            Clamp(style.highlight.z, 0.0f, 1.0f), 1.0f};
    VFX_ComposeEarthCrackRadial(wave->center, wave->radius * 1.02f, &cfg);
}

static void Shockwave_Update(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    s_shockwaveAnimTime += dt;
    for (int i = 0; i < SHOCKWAVE_POOL_MAX; ++i) {
        ShockwaveSlot *wave = &s_shockwavePool[i];
        if (!wave->active) continue;
        wave->elapsed += dt;
        if (wave->desc.crackReveal && !wave->crackSpawned &&
            wave->elapsed >= wave->anticipation) {
            wave->crackSpawned = true;
            Shockwave_SpawnCrackReveal(wave);
        }
        if (wave->elapsed >= wave->anticipation + wave->duration) wave->active = false;
    }
}

static void Shockwave_DrawPool(void)
{
    for (int i = 0; i < SHOCKWAVE_POOL_MAX; ++i) {
        const ShockwaveSlot *wave = &s_shockwavePool[i];
        if (!wave->active) continue;
        if (wave->desc.cruise) {
            VFX_ShockwaveDesc cruise = wave->desc;
            float fadeIn = Clamp(wave->elapsed / 0.15f, 0.0f, 1.0f);
            float fadeOut = Clamp((wave->duration - wave->elapsed) / 0.30f, 0.0f, 1.0f);
            cruise.intensity *= fadeIn < fadeOut ? fadeIn : fadeOut;
            cruise.flowTime = wave->elapsed;
            VFX_ComposeShockwaveEx(wave->center, wave->normal, wave->mat,
                                   wave->radius, 0.42f, &cruise);
        } else if (wave->anticipation > 0.0f && wave->elapsed < wave->anticipation) {
            float g = Clamp(wave->elapsed / wave->anticipation, 0.001f, 0.999f);
            VFX_ShockwaveDesc gather = wave->desc;
            gather.inward = true;
            gather.anticipationSec = 0.0f;
            gather.crackReveal = false;
            gather.echoExtra = 0;
            gather.intensity *= 0.85f;
            VFX_ComposeShockwaveEx(wave->center, wave->normal, wave->mat,
                                   wave->radius * 0.62f, g, &gather);
        } else {
            float t = Clamp((wave->elapsed - wave->anticipation) / wave->duration,
                            0.001f, 0.999f);
            VFX_ComposeShockwaveEx(wave->center, wave->normal, wave->mat, wave->radius,
                                   t, &wave->desc);
        }
    }
}
