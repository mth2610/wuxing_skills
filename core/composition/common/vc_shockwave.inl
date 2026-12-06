// ── Unified Shockwave: Volumetric Pressure Dome / 3D Sphere / Flat Disc ──────
// Merges planar Shockwave Disc, 3D Shockwave Sphere, and a sculpted terrain-hugging
// Volumetric Toroidal/Dome Pressure Wall into one primary with HDR bloom support.

#define SHOCKWAVE_DISC_MAX_SLICES 96
#define SHOCKWAVE_RIM_STEPS  8
#define SHOCKWAVE_POOL_MAX   16
#define SHOCKWAVE_VOL_SLICES 48
#define SHOCKWAVE_VOL_RINGS  12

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
    "KIEM KHI TRAM", "KIM QUANG CHAN", "HUYET MA SAT",
    "HAN BANG CHAN", "CUU THIEN LOI KIEP", "BAT PHUONG CHAN"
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
    int primary, highlight, shadow, intensity, bloomBoost, emissionPass;
} ShockwaveDiscShader;

typedef struct {
    Shader shader;
    int wave, variant, primary, highlight, shadow, detail, layer;
} ShockwaveSphereShader;

static ShockwaveDiscShader s_shockwaveDisc;
static ShockwaveSphereShader s_shockwaveSphere;
static bool s_shockwaveTuningInit;
static float s_shockwaveBand = 1.0f;
static float s_shockwaveThickness = 1.0f;
static float s_shockwaveAlpha = 1.0f;

static void Shockwave_InitShader(void)
{
    ShockwaveDiscShader *s = &s_shockwaveDisc;
    if (s->shader.id == 0) {
        s->shader = ResourceManager_LoadShader("core/shaders/shockwave_disc.vs",
                                               "core/shaders/shockwave_disc.fs");
        if (s->shader.id != 0) {
            s->motion       = GetShaderLocation(s->shader, "u_motion");
            s->shape        = GetShaderLocation(s->shader, "u_shape");
            s->variant      = GetShaderLocation(s->shader, "u_variant");
            s->axisA        = GetShaderLocation(s->shader, "u_axisA");
            s->axisB        = GetShaderLocation(s->shader, "u_axisB");
            s->primary      = GetShaderLocation(s->shader, "u_primary");
            s->highlight    = GetShaderLocation(s->shader, "u_highlight");
            s->shadow       = GetShaderLocation(s->shader, "u_shadow");
            s->intensity    = GetShaderLocation(s->shader, "u_intensity");
            s->bloomBoost   = GetShaderLocation(s->shader, "u_bloomBoost");
            s->emissionPass = GetShaderLocation(s->shader, "u_emissionPass");
        }
    }

    ShockwaveSphereShader *sp = &s_shockwaveSphere;
    if (sp->shader.id == 0) {
        sp->shader = ResourceManager_LoadShader("core/shaders/shockwave_sphere.vs",
                                                "core/shaders/shockwave_sphere.fs");
        if (sp->shader.id != 0) {
            sp->wave      = GetShaderLocation(sp->shader, "u_wave");
            sp->variant   = GetShaderLocation(sp->shader, "u_variant");
            sp->primary   = GetShaderLocation(sp->shader, "u_primary");
            sp->highlight = GetShaderLocation(sp->shader, "u_highlight");
            sp->shadow    = GetShaderLocation(sp->shader, "u_shadow");
            sp->detail    = GetShaderLocation(sp->shader, "u_detail");
            sp->layer     = GetShaderLocation(sp->shader, "u_layer");
        }
    }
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
    return n;
}

#define SHOCKWAVE_TERRAIN_SAMPLES 24
typedef struct {
    bool on;
    float refRadius;
    float midDy[SHOCKWAVE_TERRAIN_SAMPLES + 1];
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
    float dm = s_shockTerrain.midDy[i] + (s_shockTerrain.midDy[i + 1] - s_shockTerrain.midDy[i]) * t;
    float do_ = s_shockTerrain.dy[i] + (s_shockTerrain.dy[i + 1] - s_shockTerrain.dy[i]) * t;
    float k = radius / s_shockTerrain.refRadius;
    if (k < 0.0f) k = 0.0f;
    if (k <= 0.5f) return dm * (k * 2.0f);
    if (k <= 1.0f) return dm + (do_ - dm) * ((k - 0.5f) * 2.0f);
    return do_ * (k > 1.5f ? 1.5f : k);
}

static void Shockwave_SampleTerrain(Vector3 center, Vector3 n, Vector3 axisA, Vector3 axisB,
                                    float ringRadius)
{
    s_shockTerrain.on = false;
    if (n.y < 0.7f) return;
    float g0 = VFX_GroundHeightFromMap(center.x, center.z, NULL);
    if (!(g0 > -1000.0f)) return;
    s_shockTerrain.refRadius = fmaxf(ringRadius, 0.25f);
    for (int i = 0; i < SHOCKWAVE_TERRAIN_SAMPLES; ++i) {
        float a = 2.0f * PI * (float)i / (float)SHOCKWAVE_TERRAIN_SAMPLES;
        float ca = cosf(a), sa = sinf(a);
        float rx = axisA.x * ca + axisB.x * sa;
        float rz = axisA.z * ca + axisB.z * sa;
        float gm = VFX_GroundHeightFromMap(center.x + rx * (0.5f * s_shockTerrain.refRadius),
                                           center.z + rz * (0.5f * s_shockTerrain.refRadius), NULL);
        float go = VFX_GroundHeightFromMap(center.x + rx * s_shockTerrain.refRadius,
                                           center.z + rz * s_shockTerrain.refRadius, NULL);
        s_shockTerrain.midDy[i] = (gm > -1000.0f) ? (gm - g0 + 0.03f) : 0.0f;
        s_shockTerrain.dy[i]    = (go > -1000.0f) ? (go - g0 + 0.03f) : 0.0f;
    }
    s_shockTerrain.midDy[SHOCKWAVE_TERRAIN_SAMPLES] = s_shockTerrain.midDy[0];
    s_shockTerrain.dy[SHOCKWAVE_TERRAIN_SAMPLES]    = s_shockTerrain.dy[0];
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
    float mid = outer * 0.5f;
    rlCheckRenderBatchLimit(slices * (SHOCKWAVE_RIM_STEPS + 2) * 4);
    rlBegin(RL_QUADS);
    for (int i = 0; i < slices; ++i) {
        Shockwave_DiscVertex(center, normal, rays[i], 0.0f, turns[i], 0.0f);
        Shockwave_DiscVertex(center, normal, rays[i + 1], 0.0f, turns[i + 1], 0.0f);
        Shockwave_DiscVertex(center, normal, rays[i + 1], radius * mid, turns[i + 1], mid);
        Shockwave_DiscVertex(center, normal, rays[i], radius * mid, turns[i], mid);

        Shockwave_DiscVertex(center, normal, rays[i], radius * mid, turns[i], mid);
        Shockwave_DiscVertex(center, normal, rays[i + 1], radius * mid, turns[i + 1], mid);
        Shockwave_DiscVertex(center, normal, rays[i + 1], radius * outer, turns[i + 1], outer);
        Shockwave_DiscVertex(center, normal, rays[i], radius * outer, turns[i], outer);
    }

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
            Shockwave_DiscVertex(c0, Vector3Add(rays[i], down), rays[i], r0, turns[i], -1.0f - v0);
            Shockwave_DiscVertex(c0, Vector3Add(rays[i + 1], down), rays[i + 1], r0, turns[i + 1], -1.0f - v0);
            Shockwave_DiscVertex(c1, Vector3Add(rays[i + 1], up), rays[i + 1], r1, turns[i + 1], -1.0f - v1);
            Shockwave_DiscVertex(c1, Vector3Add(rays[i], up), rays[i], r1, turns[i], -1.0f - v1);
        }
    }
    rlEnd();
}

// Sculpted 3D Volumetric Pressure Wall / Dome arching cleanly over uneven terrain
static void Shockwave_DrawVolumetricDome(Vector3 center, Vector3 normal, Vector3 axisA, Vector3 axisB,
                                         float frontR, float innerR, float archH,
                                         float arcCenter, float arcHalfSpan, int slices)
{
    if (slices > SHOCKWAVE_VOL_SLICES) slices = SHOCKWAVE_VOL_SLICES;
    if (slices < 8) slices = 8;

    rlCheckRenderBatchLimit(slices * SHOCKWAVE_VOL_RINGS * 6);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 255, 255, 255);

    for (int j = 0; j < SHOCKWAVE_VOL_RINGS; ++j) {
        float v0 = (float)j / (float)SHOCKWAVE_VOL_RINGS;
        float v1 = (float)(j + 1) / (float)SHOCKWAVE_VOL_RINGS;

        // Cross-section profile: sweeps upward from ground inner wake to billowing nose at ground
        float theta0 = v0 * PI;
        float theta1 = v1 * PI;
        float r0 = innerR + (frontR - innerR) * (0.5f - 0.5f * cosf(theta0)) + 0.08f * frontR * sinf(theta0);
        float r1 = innerR + (frontR - innerR) * (0.5f - 0.5f * cosf(theta1)) + 0.08f * frontR * sinf(theta1);
        float y0 = archH * powf(sinf(theta0), 0.72f) - 0.04f;
        float y1 = archH * powf(sinf(theta1), 0.72f) - 0.04f;

        float nRad0 = -cosf(theta0 * 0.85f);
        float nUp0  = sinf(theta0 * 0.85f) + 0.25f;
        float nRad1 = -cosf(theta1 * 0.85f);
        float nUp1  = sinf(theta1 * 0.85f) + 0.25f;

        for (int i = 0; i < slices; ++i) {
            float u0 = arcCenter + arcHalfSpan * (2.0f * (float)i / (float)slices - 1.0f);
            float u1 = arcCenter + arcHalfSpan * (2.0f * (float)(i + 1) / (float)slices - 1.0f);

            Vector3 ray0 = Vector3Add(Vector3Scale(axisA, cosf(u0 * 2.0f * PI)),
                                      Vector3Scale(axisB, sinf(u0 * 2.0f * PI)));
            Vector3 ray1 = Vector3Add(Vector3Scale(axisA, cosf(u1 * 2.0f * PI)),
                                      Vector3Scale(axisB, sinf(u1 * 2.0f * PI)));

            Vector3 p00 = Vector3Add(Vector3Add(center, Vector3Scale(ray0, r0)), Vector3Scale(normal, y0));
            Vector3 p01 = Vector3Add(Vector3Add(center, Vector3Scale(ray1, r0)), Vector3Scale(normal, y0));
            Vector3 p10 = Vector3Add(Vector3Add(center, Vector3Scale(ray0, r1)), Vector3Scale(normal, y1));
            Vector3 p11 = Vector3Add(Vector3Add(center, Vector3Scale(ray1, r1)), Vector3Scale(normal, y1));

            p00.y += Shockwave_TerrainOffset(u0, r0);
            p01.y += Shockwave_TerrainOffset(u1, r0);
            p10.y += Shockwave_TerrainOffset(u0, r1);
            p11.y += Shockwave_TerrainOffset(u1, r1);

            Vector3 n00 = Vector3Normalize(Vector3Add(Vector3Scale(ray0, nRad0), Vector3Scale(normal, nUp0)));
            Vector3 n01 = Vector3Normalize(Vector3Add(Vector3Scale(ray1, nRad0), Vector3Scale(normal, nUp0)));
            Vector3 n10 = Vector3Normalize(Vector3Add(Vector3Scale(ray0, nRad1), Vector3Scale(normal, nUp1)));
            Vector3 n11 = Vector3Normalize(Vector3Add(Vector3Scale(ray1, nRad1), Vector3Scale(normal, nUp1)));

            float uvV0 = (v0 < 0.08f) ? v0 : ((v1 > 0.92f) ? 1.0f - v1 : v0);
            float uvV1 = (v1 > 0.92f) ? (1.0f - v1) : v1;
            if (j == 0) uvV0 = 0.0f;
            if (j + 1 == SHOCKWAVE_VOL_RINGS) uvV1 = 0.0f;

            rlNormal3f(n00.x, n00.y, n00.z); rlTexCoord2f(u0, uvV0); rlVertex3f(p00.x, p00.y, p00.z);
            rlNormal3f(n10.x, n10.y, n10.z); rlTexCoord2f(u0, uvV1); rlVertex3f(p10.x, p10.y, p10.z);
            rlNormal3f(n11.x, n11.y, n11.z); rlTexCoord2f(u1, uvV1); rlVertex3f(p11.x, p11.y, p11.z);

            rlNormal3f(n00.x, n00.y, n00.z); rlTexCoord2f(u0, uvV0); rlVertex3f(p00.x, p00.y, p00.z);
            rlNormal3f(n11.x, n11.y, n11.z); rlTexCoord2f(u1, uvV1); rlVertex3f(p11.x, p11.y, p11.z);
            rlNormal3f(n01.x, n01.y, n01.z); rlTexCoord2f(u1, uvV0); rlVertex3f(p01.x, p01.y, p01.z);
        }
    }
    rlEnd();
}

static void Shockwave_ComposeVolumetricOrSphere(Vector3 center, Vector3 normal, VC_MaterialId mat,
                                                float radius, float t01, const VFX_ShockwaveDesc *d)
{
    Shockwave_InitShader();
    const ShockwaveSphereShader *s = &s_shockwaveSphere;
    Shader shader = s->shader;
    if (shader.id == 0 || s->wave < 0 || s->layer < 0) return;

    int variant = Shockwave_ValidateVariant(d->variant);
    ShockwaveStyle style = Shockwave_GetStyle((VFX_ShockwaveVariant)variant, mat);
    float intensity = (d->intensity > 0.01f ? d->intensity : 1.0f) * s_shockwaveAlpha;
    float bloomBoost = d->bloomBoost >= 0.0f ? d->bloomBoost : 1.45f;
    float thickness = d->thickness > 0.05f ? d->thickness : 1.0f;
    float front = fmaxf(0.036f, Shockwave_Front(t01, d->inward));
    float curR = radius * front;

    bool isSphere = (d->shape == VFX_SHOCKWAVE_SHAPE_SPHERE);
    Vector3 n = (Vector3LengthSqr(normal) > 1e-6f) ? Vector3Normalize(normal) : (Vector3){0.0f, 1.0f, 0.0f};
    if (!isSphere && fabsf(n.y) > 0.7f) {
        if (n.y < 0.0f) n = Vector3Negate(n);
    }
    Vector3 axisA, axisB;
    VC_PlaneFrame(n, &axisA, &axisB);

    float arcHalfSpan = d->arcSpan > 0.0f ? Clamp(d->arcSpan / (4.0f * PI), 0.001f, 0.5f) : 0.5f;
    float arcCenter = 0.0f;
    if (arcHalfSpan < 0.499f) {
        float fa = Vector3DotProduct(d->arcForward, axisA), fb = Vector3DotProduct(d->arcForward, axisB);
        if (fa * fa + fb * fb > 1e-6f) arcCenter = atan2f(fb, fa) / (2.0f * PI);
    } else {
        arcHalfSpan = 0.5f;
    }

    if (!isSphere) {
        Shockwave_SampleTerrain(center, n, axisA, axisB, curR);
    }

    Vector4 wave = {t01, Shockwave_Seed(center, d->seed), style.swirl, curR};
    Vector3 detail = {intensity, style.seconds, bloomBoost};
    int quality = GfxQuality_Get();
    int rings = quality >= GFX_HIGH ? 30 : (quality >= GFX_MED ? 22 : 14);
    int slices = quality >= GFX_HIGH ? 44 : (quality >= GFX_MED ? 32 : 20);
    int volSlices = (int)ceilf((float)SHOCKWAVE_VOL_SLICES * arcHalfSpan * 2.0f);

    rlDrawRenderBatchActive();
    if (!isSphere) rlDisableBackfaceCulling();

    for (int pass = 0; pass < 2; ++pass) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED, false);
        SkillManager_BeginShader(shader);
        SetShaderValue(shader, s->wave, &wave, SHADER_UNIFORM_VEC4);
        SetShaderValue(shader, s->variant, &variant, SHADER_UNIFORM_INT);
        SetShaderValue(shader, s->primary, &style.primary, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->highlight, &style.highlight, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->shadow, &style.shadow, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->detail, &detail, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader, s->layer, &pass, SHADER_UNIFORM_INT);

        if (isSphere) {
            DrawCoreSphere(center, curR, rings, slices, WHITE);
        } else {
            float innerR = curR * Clamp(0.32f - 0.10f * (thickness - 1.0f), 0.08f, 0.72f);
            float archH = fmaxf(0.45f, radius * (0.34f - 0.08f * t01) * thickness);
            Shockwave_DrawVolumetricDome(center, n, axisA, axisB, curR, innerR, archH,
                                         arcCenter, arcHalfSpan, volSlices);
        }
        rlDrawRenderBatchActive();

        if (pass == 1 && t01 < 0.26f) {
            const int core = 2;
            float burstRadius = radius * (0.04f + 0.42f * powf(t01 / 0.26f, 0.6f));
            Vector3 corePos = isSphere ? center : Vector3Add(center, Vector3Scale(n, burstRadius * 0.45f));
            SetShaderValue(shader, s->layer, &core, SHADER_UNIFORM_INT);
            DrawCoreSphere(corePos, burstRadius, 12, 18, WHITE);
            rlDrawRenderBatchActive();
        }
        SkillManager_EndShader();
        VFXRender_EndDraw(&scope);
    }

    s_shockTerrain.on = false;
    rlEnableBackfaceCulling();
    rlDrawRenderBatchActive();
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

    VFX_ShockwaveDesc d = desc ? *desc : VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    d.shape = Shockwave_ValidateShape(d.shape);
    if (d.shape != VFX_SHOCKWAVE_SHAPE_DISC) {
        Shockwave_ComposeVolumetricOrSphere(center, normal, mat, radius, t01, &d);
        return;
    }

    Shockwave_InitShader();
    const ShockwaveDiscShader *s = &s_shockwaveDisc;
    Shader shader = s->shader;
    if (shader.id == 0 || s->motion < 0 || s->emissionPass < 0) return;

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
    float bloomBoost = d.bloomBoost >= 0.0f ? d.bloomBoost : 1.45f;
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
        if (s->bloomBoost >= 0) SetShaderValue(shader, s->bloomBoost, &bloomBoost, SHADER_UNIFORM_FLOAT);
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
