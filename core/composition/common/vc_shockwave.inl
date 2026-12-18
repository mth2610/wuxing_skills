#include "shockwave_profile.h"

#define SHOCKWAVE_POLAR_MAX_SLICES 96
#define SHOCKWAVE_POOL_MAX 16

typedef struct {
    Vector3 primary, highlight, shadow;
    float swirl;
} ShockwaveStyle;

static const ShockwaveStyle k_shockwaveStyles[VFX_SHOCKWAVE_VARIANT_COUNT] = {
    [VFX_SHOCKWAVE_SWORD_QI]      = {{0.10f, 0.55f, 1.00f}, {0.90f, 0.98f, 1.00f}, {0.02f, 0.16f, 0.52f},  2.8f},
    [VFX_SHOCKWAVE_GOLD]          = {{1.00f, 0.55f, 0.08f}, {1.00f, 0.94f, 0.66f}, {0.55f, 0.16f, 0.01f},  1.2f},
    [VFX_SHOCKWAVE_BLOOD]         = {{0.90f, 0.03f, 0.10f}, {1.00f, 0.43f, 0.29f}, {0.36f, 0.00f, 0.03f}, -3.2f},
    [VFX_SHOCKWAVE_FROST]         = {{0.22f, 0.66f, 1.00f}, {0.91f, 0.99f, 1.00f}, {0.03f, 0.22f, 0.54f},  0.35f},
    [VFX_SHOCKWAVE_THUNDER]       = {{0.52f, 0.20f, 1.00f}, {0.95f, 0.90f, 1.00f}, {0.18f, 0.03f, 0.52f},  0.8f},
    [VFX_SHOCKWAVE_EIGHT_WINDS]   = {{0.04f, 0.85f, 0.64f}, {0.86f, 1.00f, 0.96f}, {0.01f, 0.28f, 0.24f},  1.0f},
    [VFX_SHOCKWAVE_SOLAR_INFERNO] = {{0.96f, 0.28f, 0.06f}, {1.00f, 0.86f, 0.46f}, {0.14f, 0.03f, 0.02f},  1.9f},
};

static const char *k_shockwaveNames[VFX_SHOCKWAVE_VARIANT_COUNT] = {
    "KIEM KHI TRAM", "KIM QUANG CHAN", "HUYET MA SAT",
    "HAN BANG CHAN", "CUU THIEN LOI KIEP", "BAT PHUONG CHAN",
    "XICH DUONG LIET CHAN"
};

static const char *const k_shockwaveShapeNames[VFX_SHOCKWAVE_SHAPE_COUNT] = {
    "VOLUMETRIC DOME",
    "SPHERE SHELL",
    "FLAT DISC"
};

static VFX_ShockwaveVariant Shockwave_ValidateVariant(VFX_ShockwaveVariant variant)
{
    return (unsigned int)variant < VFX_SHOCKWAVE_VARIANT_COUNT ? variant : VFX_SHOCKWAVE_GOLD;
}

static VFX_ShockwaveShape Shockwave_ValidateShape(VFX_ShockwaveShape shape)
{
    return (unsigned int)shape < VFX_SHOCKWAVE_SHAPE_COUNT ? shape : VFX_SHOCKWAVE_SHAPE_VOLUMETRIC;
}

static ShockwaveStyle Shockwave_GetStyle(VFX_ShockwaveVariant variant, VC_MaterialId mat)
{
    ShockwaveStyle style = k_shockwaveStyles[variant];
    if ((unsigned int)mat < VC_MAT_COUNT) {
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
    if (seed != 0u) return (float)(seed & 0xFFFFu) * (17.0f / 65536.0f);
    float phase = fmodf(center.x, 17.0f) * 13.7f +
                  fmodf(center.y, 17.0f) * 3.1f + fmodf(center.z, 17.0f) * 7.3f;
    return fmodf(fabsf(phase), 17.0f);
}

typedef struct {
    Shader shader;
    int wave, profile, optics, variant;
    int primary, highlight, shadow;
    int arcAxis, arcNormal, arcCos;
    int echo; // u_echo (disc shader only; -1 on the sphere program)
} ShockwaveShader;

static ShockwaveShader s_shockwaveDisc;
static ShockwaveShader s_shockwaveSphere;
static bool s_shockwaveTuningInit;
static float s_shockwaveBand = 1.0f;
static float s_shockwaveThickness = 1.0f;
static float s_shockwaveAlpha = 1.0f;

static void Shockwave_LoadShader(ShockwaveShader *s, const char *vs, const char *fs)
{
    if (s->shader.id != 0) return;
    s->shader = ResourceManager_LoadShader(vs, fs);
    if (s->shader.id == 0 || s->shader.id == rlGetShaderIdDefault()) return;

    s->wave      = GetShaderLocation(s->shader, "u_wave");
    s->profile   = GetShaderLocation(s->shader, "u_profile");
    s->optics    = GetShaderLocation(s->shader, "u_optics");
    s->variant   = GetShaderLocation(s->shader, "u_variant");
    s->primary   = GetShaderLocation(s->shader, "u_primary");
    s->highlight = GetShaderLocation(s->shader, "u_highlight");
    s->shadow    = GetShaderLocation(s->shader, "u_shadow");
    s->arcAxis   = GetShaderLocation(s->shader, "u_arcAxis");
    s->arcNormal = GetShaderLocation(s->shader, "u_arcNormal");
    s->arcCos    = GetShaderLocation(s->shader, "u_arcCos");
    s->echo      = GetShaderLocation(s->shader, "u_echo");
}

static const char *const k_shockFrontShapeNames[VFX_SHOCK_FRONT_COUNT] = {
    "ROUND", "OCTAGON", "LOTUS8", "JAGGED"
};

static VFX_ShockwaveFrontShape Shockwave_ValidateFrontShape(VFX_ShockwaveFrontShape shape)
{
    return (unsigned int)shape < VFX_SHOCK_FRONT_COUNT ? shape : VFX_SHOCK_FRONT_ROUND;
}

static void Shockwave_InitShader(void)
{
    Shockwave_LoadShader(&s_shockwaveDisc, "core/shaders/shockwave_disc.vs",
                         "core/shaders/shockwave_disc.fs");
    Shockwave_LoadShader(&s_shockwaveSphere, "core/shaders/shockwave_sphere.vs",
                         "core/shaders/shockwave_sphere.fs");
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
        .name = "Arc Span", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->arcSpan, .minFloat = 0.5f, .maxFloat = 2.0f * PI, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Inward", .group = "Shockwave", .type = VFX_PARAM_BOOL, .valPtr = &cfg->inward
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Front Shape", .group = "Shockwave", .type = VFX_PARAM_ENUM,
        .valPtr = &cfg->frontShape, .enumNames = k_shockFrontShapeNames,
        .enumCount = VFX_SHOCK_FRONT_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCK_FRONT_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Extra Echoes", .group = "Shockwave", .type = VFX_PARAM_INT,
        .valPtr = &cfg->echoExtra, .minInt = 0, .maxInt = 2, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Anticipation s (spawn)", .group = "Shockwave", .type = VFX_PARAM_FLOAT,
        .valPtr = &cfg->anticipationSec, .minFloat = 0.0f, .maxFloat = 2.0f, .stepFloat = 0.05f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Crack Reveal (spawn)", .group = "Shockwave", .type = VFX_PARAM_BOOL, .valPtr = &cfg->crackReveal
    };
    return n;
}

typedef struct {
    Vector3 n, a, b, forward;
    float halfArc;
} ShockwaveFrame;

typedef struct {
    Vector3 ray;
    float front, back, ahead;
    float height;
    float groundBack, groundFront, groundAhead;
} ShockwaveRay;

typedef struct {
    Vector3 position, normal;
    float distance;
} ShockwaveVertex;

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

static ShockwaveFrame Shockwave_MakeFrame(Vector3 normal, const VFX_ShockwaveDesc *d, bool sphere)
{
    ShockwaveFrame f;
    f.n = Shockwave_Unit(normal, (Vector3){0.0f, 1.0f, 0.0f});
    if (!sphere && f.n.y < -0.7f) f.n = Vector3Negate(f.n);
    VC_PlaneFrame(f.n, &f.a, &f.b);
    f.halfArc = isfinite(d->arcSpan) && d->arcSpan > 0.0f
        ? Clamp(d->arcSpan * 0.5f, 0.0063f, PI) : PI;
    Vector3 forward = Shockwave_Unit(d->arcForward, f.a);
    forward = Vector3Subtract(forward, Vector3Scale(f.n, Vector3DotProduct(forward, f.n)));
    f.forward = Shockwave_Unit(forward, f.a);
    f.a = f.forward;
    f.b = Vector3CrossProduct(f.n, f.a);
    return f;
}

static float Shockwave_Lobe(float angle, float seed, VFX_ShockwaveVariant variant)
{
    float a = angle + seed;
    switch (variant) {
        case VFX_SHOCKWAVE_SWORD_QI:
            return 0.80f * cosf(2.0f * a) - 0.20f * sinf(4.0f * a);
        case VFX_SHOCKWAVE_BLOOD:
            return 0.64f * cosf(3.0f * a) + 0.36f * sinf(7.0f * a);
        case VFX_SHOCKWAVE_FROST:
            return 0.45f * cosf(12.0f * a) + 0.25f * cosf(24.0f * a) + 0.30f * sinf(5.0f * a);
        case VFX_SHOCKWAVE_THUNDER:
            return 0.58f * sinf(7.0f * a) + 0.27f * cosf(13.0f * a) + 0.15f * sinf(19.0f * a);
        case VFX_SHOCKWAVE_EIGHT_WINDS:
            return 0.78f * cosf(8.0f * a) - 0.22f * cosf(16.0f * a);
        case VFX_SHOCKWAVE_SOLAR_INFERNO:
            return 0.55f * sinf(5.0f * a) + 0.30f * cosf(11.0f * a) + 0.15f * sinf(17.0f * a);
        default:
            return 0.46f * sinf(5.0f * a) + 0.32f * cosf(9.0f * a) + 0.22f * cosf(2.0f * a);
    }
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

static float Shockwave_TerrainDelta(Vector3 center, Vector3 ray, float radius, float weight)
{
    Vector3 p = Vector3Add(center, Vector3Scale(ray, radius));
    float ground = VFX_GroundHeightFromMap(p.x, p.z, NULL);
    return isfinite(ground) && ground >= -1000.0f ? weight * (ground + 0.032f - p.y) : 0.0f;
}

static ShockwaveVertex Shockwave_PolarVertex(Vector3 center, Vector3 normal, const ShockwaveRay *ray,
                                            float radius, float direction, float archWidth, float d)
{
    float radial = fmaxf(0.0f, ray->front + d * direction);
    float end = d < 0.0f ? ray->back : ray->ahead;
    float groundEnd = d < 0.0f ? ray->groundBack : ray->groundAhead;
    float groundSlope = fabsf(end) > 1e-6f ? (groundEnd - ray->groundFront) / end : 0.0f;
    float archSlope;
    float arch = Shockwave_Arch(d, archWidth, &archSlope);
    Vector3 p = Vector3Add(center, Vector3Scale(ray->ray, radial * radius));
    p = Vector3Add(p, Vector3Scale(normal, ray->height * arch));
    p.y += ray->groundFront + d * groundSlope;
    Vector3 tangent = Vector3Add(ray->ray, Vector3Scale(normal, direction * ray->height * archSlope / radius));
    tangent.y += direction * groundSlope / radius;
    Vector3 across = Vector3CrossProduct(normal, ray->ray);
    return (ShockwaveVertex){p, Vector3Normalize(Vector3CrossProduct(tangent, across)), d};
}

static void Shockwave_EmitVertex(const ShockwaveVertex *v, float u)
{
    rlNormal3f(v->normal.x, v->normal.y, v->normal.z);
    rlTexCoord2f(u, v->distance);
    rlVertex3f(v->position.x, v->position.y, v->position.z);
}

static void Shockwave_DrawPolar(Vector3 center, const ShockwaveFrame *f, float radius, float front,
                               float direction, float wake, float lead, float height, float archWidth,
                               float phase, VFX_ShockwaveVariant variant, VFX_ShockwaveFrontShape frontShape,
                               int slices, int wakeRows)
{
    ShockwaveRay rays[SHOCKWAVE_POLAR_MAX_SLICES + 1];
    float weight = Shockwave_TerrainWeight(center, f->n, radius);
    for (int i = 0; i <= slices; ++i) {
        if (i == slices && f->halfArc == PI) {
            rays[i] = rays[0];
            break;
        }
        float u = (float)i / (float)slices;
        float angle = (2.0f * u - 1.0f) * f->halfArc;
        ShockwaveRay *r = &rays[i];
        *r = (ShockwaveRay){0};
        r->ray = Vector3Add(Vector3Scale(f->a, cosf(angle)), Vector3Scale(f->b, sinf(angle)));
        float lobe = Shockwave_Lobe(angle, phase, variant);
        if (frontShape == VFX_SHOCK_FRONT_ROUND) {
            r->front = Shockwave_LobedFront(front, lobe);
        } else {
            float mul = Shockwave_FrontShapeMul((int)frontShape, angle, phase, front);
            r->front = fminf(front * mul, 1.25f);
        }
        // Let the ends of a cut skim the floor. Lift the centre of each
        // stroke above the next one while keeping collision radius unchanged.
        float relief = variant == VFX_SHOCKWAVE_SWORD_QI ? 0.43f : 0.29f;
        r->height = height * (0.73f + relief * lobe + 0.10f * sinf(angle * 5.0f - phase));
        Shockwave_StripBounds(r->front, direction, wake, lead, &r->back, &r->ahead);
        if (weight > 0.0f) {
            r->groundBack = Shockwave_TerrainDelta(center, r->ray,
                radius * fmaxf(0.0f, r->front + direction * r->back), weight);
            r->groundFront = Shockwave_TerrainDelta(center, r->ray, radius * r->front, weight);
            r->groundAhead = Shockwave_TerrainDelta(center, r->ray,
                radius * fmaxf(0.0f, r->front + direction * r->ahead), weight);
        }
    }

    const int leadRows = 3;
    ShockwaveVertex rows[2][SHOCKWAVE_POLAR_MAX_SLICES + 1];
    ShockwaveVertex *prev = rows[0], *next = rows[1];
    for (int i = 0; i <= slices; ++i) {
        prev[i] = Shockwave_PolarVertex(center, f->n, &rays[i], radius, direction, archWidth, rays[i].back);
    }
    rlCheckRenderBatchLimit(slices * (wakeRows + leadRows) * 4);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    for (int row = 1 - wakeRows; row <= leadRows; ++row) {
        bool trailing = row < 0;
        float v = fabsf((float)row / (float)(trailing ? wakeRows : leadRows));
        for (int i = 0; i <= slices; ++i) {
            const ShockwaveRay *r = &rays[i];
            float d = (trailing ? r->back : r->ahead) * v;
            next[i] = Shockwave_PolarVertex(center, f->n, r, radius, direction, archWidth, d);
        }
        for (int i = 0; i < slices; ++i) {
            float u0 = (float)i / (float)slices, u1 = (float)(i + 1) / (float)slices;
            Shockwave_EmitVertex(&prev[i], u0);
            Shockwave_EmitVertex(&prev[i + 1], u1);
            Shockwave_EmitVertex(&next[i + 1], u1);
            Shockwave_EmitVertex(&next[i], u0);
        }
        ShockwaveVertex *swap = prev;
        prev = next;
        next = swap;
    }
    rlEnd();
}

static float Shockwave_PositiveControl(float value, float fallback, float low, float high)
{
    return isfinite(value) && value > 0.0f ? Clamp(value, low, high) : fallback;
}

void VFX_ComposeShockwaveEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                            float radius, float t01, const VFX_ShockwaveDesc *desc)
{
    if (!(t01 > 0.0f && t01 < 1.0f) || !Shockwave_FinitePosition(center)) return;
    radius = Shockwave_PositiveControl(radius, 3.0f, 0.001f, 10000.0f);
    if (!s_shockwaveTuningInit) {
        Tuning_RegisterFloat("shock_band", &s_shockwaveBand, 1.0f);
        Tuning_RegisterFloat("shock_thick", &s_shockwaveThickness, 1.0f);
        Tuning_RegisterFloat("shock_alpha", &s_shockwaveAlpha, 1.0f);
        s_shockwaveTuningInit = true;
    }

    VFX_ShockwaveDesc d = desc ? *desc : VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    d.shape = Shockwave_ValidateShape(d.shape);
    d.variant = Shockwave_ValidateVariant(d.variant);
    d.frontShape = Shockwave_ValidateFrontShape(d.frontShape);
    d.echoExtra = Clamp(d.echoExtra, 0, 2);
    float alpha = isfinite(s_shockwaveAlpha) ? Clamp(s_shockwaveAlpha, 0.0f, 3.0f) : 1.0f;
    float front = Shockwave_Front(t01, d.inward);
    float life = Shockwave_Life(t01, front, d.inward) * alpha *
                 Shockwave_PositiveControl(d.intensity, 1.0f, 0.01f, 3.0f);
    if (life < 0.001f) return;

    bool sphere = d.shape == VFX_SHOCKWAVE_SHAPE_SPHERE;
    bool dome = d.shape == VFX_SHOCKWAVE_SHAPE_VOLUMETRIC;
    Shockwave_InitShader();
    const ShockwaveShader *s = sphere ? &s_shockwaveSphere : &s_shockwaveDisc;
    Shader shader = s->shader;
    if (shader.id == 0 || shader.id == rlGetShaderIdDefault() || s->wave < 0) return;

    ShockwaveFrame frame = Shockwave_MakeFrame(normal, &d, sphere);
    ShockwaveStyle style = Shockwave_GetStyle(d.variant, mat);
    float seed = Shockwave_Seed(center, d.seed);
    float thickness = Shockwave_PositiveControl(d.thickness, 1.0f, 0.15f, 3.0f) *
                      Shockwave_PositiveControl(s_shockwaveThickness, 1.0f, 0.15f, 2.0f);
    float band = Shockwave_PositiveControl(s_shockwaveBand, 1.0f, 0.15f, 2.0f);
    float width = (0.024f + 0.010f * t01) * Clamp(sqrtf(thickness) * band, 0.3f, 2.5f);
    float bloom = isfinite(d.bloomBoost) && d.bloomBoost >= 0.0f ? fminf(d.bloomBoost, 4.0f) : 1.45f;
    float echo = Shockwave_EchoDistance(t01, d.inward);
    float echo2 = Shockwave_EchoDistanceDelay(t01, d.inward, 0.28f);
    float echo3 = Shockwave_EchoDistanceDelay(t01, d.inward, 0.42f);
    float wake = fmaxf(echo + width * 2.8f, 0.19f + width * 2.1f);
    if (d.echoExtra >= 1) wake = fmaxf(wake, echo2 + width * 2.2f);
    if (d.echoExtra >= 2) wake = fmaxf(wake, echo3 + width * 1.8f);
    Vector4 echoExtra = {echo2, d.echoExtra >= 1 ? 0.85f : 0.0f,
                         echo3, d.echoExtra >= 2 ? 0.60f : 0.0f};
    float lead = fmaxf(width * 2.8f, 0.069f);
    float curR = radius * front;
    bool partial = frame.halfArc < PI;
    float turn = style.swirl * front * (d.variant == VFX_SHOCKWAVE_SWORD_QI ? 0.34f : 0.14f);
    if (d.inward) turn = -turn;
    Vector4 wave = {t01, seed, sphere ? style.swirl : turn, sphere ? curR : frame.halfArc / PI};
    Vector4 profile = {width, echo, wake, lead};
    Vector4 optics = {life, bloom, Clamp(thickness, 0.25f, 3.0f), partial ? 1.0f : 0.0f};
    Vector2 arcCos = {cosf(frame.halfArc), cosf(frame.halfArc * 0.82f)};
    int variant = (int)d.variant;
    int quality = GfxQuality_Get();
    bool twoSided = !sphere || Vector3DistanceSqr(camera.position, center) < curR * curR * 1.18f;

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (twoSided) rlDisableBackfaceCulling();
    SkillManager_BeginShader(shader);
    SetShaderValue(shader, s->wave, &wave, SHADER_UNIFORM_VEC4);
    SetShaderValue(shader, s->optics, &optics, SHADER_UNIFORM_VEC4);
    SetShaderValue(shader, s->variant, &variant, SHADER_UNIFORM_INT);
    SetShaderValue(shader, s->primary, &style.primary, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s->highlight, &style.highlight, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, s->shadow, &style.shadow, SHADER_UNIFORM_VEC3);

    if (sphere) {
        SetShaderValue(shader, s->arcAxis, &frame.forward, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->arcNormal, &frame.n, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->arcCos, &arcCos, SHADER_UNIFORM_VEC2);
        int rings = quality >= GFX_HIGH ? 30 : (quality >= GFX_MED ? 22 : 14);
        int slices = quality >= GFX_HIGH ? 48 : (quality >= GFX_MED ? 32 : 22);
        if (partial && !twoSided) {
            // Draw the far part of a clipped shell before its near surface.
            rlSetCullFace(RL_CULL_FACE_FRONT);
            DrawCoreSphere(center, curR, rings, slices, WHITE);
            rlDrawRenderBatchActive();
            rlSetCullFace(RL_CULL_FACE_BACK);
        }
        DrawCoreSphere(center, curR, rings, slices, WHITE);
    } else {
        SetShaderValue(shader, s->profile, &profile, SHADER_UNIFORM_VEC4);
        if (s->echo >= 0) SetShaderValue(shader, s->echo, &echoExtra, SHADER_UNIFORM_VEC4);
        int fullSlices = quality >= GFX_HIGH ? SHOCKWAVE_POLAR_MAX_SLICES : (quality >= GFX_MED ? 64 : 40);
        int slices = Shockwave_SliceCount(frame.halfArc / PI, fullSlices);
        float height = radius * (dome ? 0.20f : 0.035f) *
                       SmoothStep01(front / 0.49f) * Clamp(sqrtf(thickness), 0.35f, 1.8f);
        float archWidth = fminf(0.16f + width * 1.6f, fminf(lead / 0.40f, wake / 1.91f));
        Shockwave_DrawPolar(center, &frame, radius, front, d.inward ? -1.0f : 1.0f,
                            wake, lead, height, archWidth, seed + turn, d.variant, d.frontShape,
                            slices, dome ? 11 : 7);
    }

    rlDrawRenderBatchActive();
    SkillManager_EndShader();
    if (twoSided) rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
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
    float anticipation;  // seconds of inward gather before the outward wave (0 = none)
    bool crackSpawned;   // crackReveal fires once, at outward launch
} ShockwaveSlot;

static ShockwaveSlot s_shockwavePool[SHOCKWAVE_POOL_MAX];
static unsigned int s_shockwaveSeedSalt = 1u;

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
    float antic = (!d.inward && isfinite(d.anticipationSec))
                      ? Clamp(d.anticipationSec, 0.0f, 2.0f) : 0.0f;
    s_shockwavePool[slot] = (ShockwaveSlot){
        .active = true, .center = center, .normal = normal, .mat = mat,
        .radius = isfinite(radius) && radius > 0.0f ? radius : 1.2f,
        .duration = isfinite(duration) && duration > 0.0f ? duration : 0.35f, .desc = d,
        .anticipation = antic, .crackSpawned = false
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
        if (wave->anticipation > 0.0f && wave->elapsed < wave->anticipation) {
            // Qi-gather: the same wave contracted inward from 0.62R to the seal.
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
