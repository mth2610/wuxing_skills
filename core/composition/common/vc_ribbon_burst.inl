// Generalized multi-variant ribbon strand burst (formerly ContactSpark).
// Supports outward burst, inward convergence, vortex converge/outward,
// gravity-arced fountain, and static radiant rays, wired to all TrailPresetId
// ribbon trail presets in core/trails/trail_recipe.h.
#include "core/tuning.h"

#define RIBBON_BURST_MAX       28
#define RIBBON_BURST_NODES     12
#define RIBBON_BURST_ASPECT    (1.0f / 28.0f)
#define RIBBON_BURST_TAG_BASE  0x52425000 /* 'RBP\0' */

static bool       s_ribbonBurstInit = false;
static float      s_ribbonBurstCount = 1.0f;
static float      s_ribbonBurstScale = 1.0f;
static SkillCurve s_ribbonBurstWidth = {0};
static SkillCurve s_ribbonBurstAlpha = {0};
static ForceField s_ribbonBurstOutwardField = {0};
static ForceField s_ribbonBurstFountainField = {0};
static VFX_RibbonBurstConfig s_liveRibbonBurstCfg;
static bool                  s_liveRibbonBurstInit = false;

static const char *const k_ribbonBurstVariantNames[VFX_RIBBON_BURST_VARIANT_COUNT] = {
    "OUTWARD BURST",
    "CONVERGE INWARD",
    "VORTEX CONVERGE",
    "VORTEX OUTWARD",
    "FOUNTAIN ARC",
    "STATIC RADIANT"
};

static void RibbonBurst_Init(void)
{
    if (s_ribbonBurstInit) return;
    Tuning_RegisterFloat("ribbon_burst_count", &s_ribbonBurstCount, 1.0f);
    Tuning_RegisterFloat("ribbon_burst_scale", &s_ribbonBurstScale, 1.0f);

    // Lens width curve: needle at both tips, widest just behind the head.
    // Overrides WISP's built-in taper (which is flat at the head).
    FloatCurve_AddStop(&s_ribbonBurstWidth, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_ribbonBurstWidth, 0.30f, 0.62f);
    FloatCurve_AddStop(&s_ribbonBurstWidth, 0.80f, 1.00f);
    FloatCurve_AddStop(&s_ribbonBurstWidth, 1.00f, 0.20f);

    // Tail alpha falls at least as fast as tail width to avoid sub-pixel dashing.
    FloatCurve_AddStop(&s_ribbonBurstAlpha, 0.00f, 0.00f);
    FloatCurve_AddStop(&s_ribbonBurstAlpha, 0.30f, 0.45f);
    FloatCurve_AddStop(&s_ribbonBurstAlpha, 0.85f, 1.00f);
    FloatCurve_AddStop(&s_ribbonBurstAlpha, 1.00f, 1.00f);

    ForceField_Clear(&s_ribbonBurstFountainField);
    ForceField_AddLayer(&s_ribbonBurstFountainField, (ForceLayer){
        .type = FORCE_GRAVITY_DIR,
        .direction = {0.0f, -1.0f, 0.0f},
        .strength = 9.81f,
    });
    ForceField_AddLayer(&s_ribbonBurstFountainField, (ForceLayer){
        .type = FORCE_DRAG,
        .strength = 0.85f,
    });

    s_ribbonBurstInit = true;
}

const char *VFX_RibbonBurstVariant_Name(VFX_RibbonBurstVariant variant)
{
    if (variant < 0 || variant >= VFX_RIBBON_BURST_VARIANT_COUNT)
        return k_ribbonBurstVariantNames[0];
    return k_ribbonBurstVariantNames[variant];
}

VFX_RibbonBurstConfig VFX_RibbonBurst_DefaultConfig(void)
{
    VFX_RibbonBurstConfig cfg = {
        .variant = VFX_RIBBON_BURST_OUTWARD,
        .trailPreset = TRAIL_PRESET_WISP,
        .material = VC_MAT_COUNT,
        .count = 22,
        .scale = 1.5f,
        .speed = 6.5f,
        .swirlSpeed = 5.5f,
        .gatherRadius = 2.3f,
        .lengthScale = 1.0f,
        .widthScale = 1.0f,
        .lifetimeScale = 1.0f,
        .coneAngleDeg = 180.0f,
        .axis = {0.0f, 1.0f, 0.0f}
    };
    return cfg;
}

VFX_RibbonBurstConfig *VFX_RibbonBurst_GetLiveConfig(void)
{
    if (!s_liveRibbonBurstInit) {
        s_liveRibbonBurstCfg = VFX_RibbonBurst_DefaultConfig();
        s_liveRibbonBurstInit = true;
    }
    return &s_liveRibbonBurstCfg;
}

int VFX_RibbonBurst_GetParams(VFX_RibbonBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    static const char *const presetNames[TRAIL_PRESET_COUNT] = {
        "Blade (Kiem Khi)", "Main Energy", "Wisp", "Backdrop",
        "Energy Silk", "Smoke (Yen Vu)", "Magic Plume", "Water Stream",
        "Sword Comet (Phi Kiem)", "Silk (Tien Doi)", "Wood Spiral (Linh Toan)",
        "Lightning (Loi Dien)", "Fire Jet (Hoa Diem)", "Dragon (Long Khi)",
        "Ink (Mac Tich)", "Talisman (Phu Van)", "Ice Shard (Han Bang)",
        "Wind Blade (Phong Nhan)", "Cross Beam (Thap Tu)", "Demonic (Ma Khi)",
        "Taiji (Thai Cuc)", "Galaxy (Tinh Ha)"
    };
    static const char *const palettes[VC_MAT_COUNT + 1] = {
        [VC_MAT_FIRE] = "Fire",
        [VC_MAT_ICE] = "Ice",
        [VC_MAT_WATER] = "Water",
        [VC_MAT_LIGHTNING] = "Lightning",
        [VC_MAT_EARTH] = "Earth",
        [VC_MAT_WOOD] = "Wood",
        [VC_MAT_METAL] = "Metal",
        [VC_MAT_TAIJI] = "Taiji",
        [VC_MAT_HOLY] = "Holy",
        [VC_MAT_VOID] = "Void",
        [VC_MAT_POISON] = "Poison",
        [VC_MAT_QI] = "Qi",
        [VC_MAT_COUNT] = "Preset Tint",
    };

    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Variant", .group = "Ribbon Burst", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->variant, .minInt = 0, .maxInt = VFX_RIBBON_BURST_VARIANT_COUNT - 1,
            .enumNames = k_ribbonBurstVariantNames, .enumCount = VFX_RIBBON_BURST_VARIANT_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Trail Preset", .group = "Ribbon Burst", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->trailPreset, .minInt = 0, .maxInt = TRAIL_PRESET_COUNT - 1,
            .enumNames = presetNames, .enumCount = TRAIL_PRESET_COUNT
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Palette", .group = "Ribbon Burst", .type = VFX_PARAM_ENUM,
            .valPtr = &cfg->material, .minInt = 0, .maxInt = VC_MAT_COUNT,
            .enumNames = palettes, .enumCount = VC_MAT_COUNT + 1
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Count", .group = "Emission", .type = VFX_PARAM_INT,
            .valPtr = &cfg->count, .minInt = 1, .maxInt = RIBBON_BURST_MAX
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Scale", .group = "Geometry", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->scale, .minFloat = 0.2f, .maxFloat = 4.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Speed (m/s)", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->speed, .minFloat = 0.5f, .maxFloat = 20.0f, .stepFloat = 0.5f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Swirl (rad/s)", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->swirlSpeed, .minFloat = -12.0f, .maxFloat = 12.0f, .stepFloat = 0.5f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Gather Radius", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->gatherRadius, .minFloat = 0.5f, .maxFloat = 6.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Length Scale", .group = "Geometry", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->lengthScale, .minFloat = 0.3f, .maxFloat = 3.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Width Scale", .group = "Geometry", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->widthScale, .minFloat = 0.3f, .maxFloat = 3.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Life Scale", .group = "Geometry", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->lifetimeScale, .minFloat = 0.3f, .maxFloat = 3.0f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Cone Angle", .group = "Motion", .type = VFX_PARAM_FLOAT,
            .valPtr = &cfg->coneAngleDeg, .minFloat = 10.0f, .maxFloat = 180.0f, .stepFloat = 5.0f
        };
    }
    return n;
}

static Vector3 RibbonBurst_NormalizeOrUp(Vector3 v)
{
    float len2 = Vector3LengthSqr(v);
    if (len2 < 1e-6f) return (Vector3){0.0f, 1.0f, 0.0f};
    return Vector3Scale(v, 1.0f / sqrtf(len2));
}

static Vector3 RibbonBurst_SampleDirection(Vector3 axis, float coneAngleDeg)
{
    if (coneAngleDeg >= 179.0f) {
        float angle = Random01() * 2.0f * PI;
        float y = Random01() * 2.0f - 1.0f;
        float r = sqrtf(fmaxf(0.0f, 1.0f - y * y));
        return (Vector3){cosf(angle) * r, y, sinf(angle) * r};
    }
    float coneRad = Clamp(coneAngleDeg, 5.0f, 180.0f) * DEG2RAD;
    return VC_DirConeUniform(axis, coneRad, Random01(), Random01());
}

static void RibbonBurst_OnStrandUpdate(int trailId, float dt)
{
    if (dt <= 0.0f) return;
    TrailEntity *t = GetTrail(trailId);
    if (!t || !t->active || t->historyCount < 2) return;

    int variant = t->ownerTag - RIBBON_BURST_TAG_BASE;
    Vector3 center = t->axisOrigin;
    Vector3 axis = t->axisDir;
    float speed = t->orbitRadius;
    float swirl = t->orbitSpeed;

    if (variant == VFX_RIBBON_BURST_CONVERGE) {
        float step = speed * dt;
        for (int h = 0; h < t->historyCount; h++) {
            Vector3 rel = Vector3Subtract(t->history[h], center);
            float r = Vector3Length(rel);
            if (r <= step || r < 0.015f) {
                t->history[h] = center;
            } else {
                t->history[h] = Vector3Add(center, Vector3Scale(rel, (r - step) / r));
            }
        }
        t->position = t->history[0];
    } else if (variant == VFX_RIBBON_BURST_VORTEX_CONVERGE) {
        float step = speed * dt;
        for (int h = 0; h < t->historyCount; h++) {
            Vector3 rel = Vector3Subtract(t->history[h], center);
            float r = Vector3Length(rel);
            if (r <= step || r < 0.015f) {
                t->history[h] = center;
            } else {
                float newR = r - step;
                rel = Vector3Scale(rel, newR / r);
                float dTheta = swirl * dt * (0.65f + 1.15f / (0.35f + newR));
                rel = Vector3RotateByAxisAngle(rel, axis, dTheta);
                t->history[h] = Vector3Add(center, rel);
            }
        }
        t->position = t->history[0];
    } else if (variant == VFX_RIBBON_BURST_VORTEX_OUTWARD) {
        float lifeRatio = (t->maxLifetime > 1e-4f) ? Clamp(t->lifetime / t->maxLifetime, 0.0f, 1.0f) : 0.0f;
        float vRad = speed * (0.35f + 0.65f * lifeRatio);
        for (int h = 0; h < t->historyCount; h++) {
            Vector3 rel = Vector3Subtract(t->history[h], center);
            float r = Vector3Length(rel);
            Vector3 rDir = (r > 1e-4f) ? Vector3Scale(rel, 1.0f / r) : axis;
            rel = Vector3Add(rel, Vector3Scale(rDir, vRad * dt));
            float dTheta = swirl * dt * (1.0f / (0.45f + 0.55f * r));
            rel = Vector3RotateByAxisAngle(rel, axis, dTheta);
            t->history[h] = Vector3Add(center, rel);
        }
        t->position = t->history[0];
    }
}

void VFX_ComposeRibbonBurstEx(Vector3 pos, const VFX_RibbonBurstConfig *inCfg)
{
    RibbonBurst_Init();
    VFX_RibbonBurstConfig cfg = inCfg ? *inCfg : VFX_RibbonBurst_DefaultConfig();
    if (cfg.scale <= 0.0f) return;

    VFX_RibbonBurstVariant variant = cfg.variant;
    if (variant < 0 || variant >= VFX_RIBBON_BURST_VARIANT_COUNT)
        variant = VFX_RIBBON_BURST_OUTWARD;

    TrailPresetId preset = cfg.trailPreset;
    if (preset < 0 || preset >= TRAIL_PRESET_COUNT)
        preset = TRAIL_PRESET_WISP;

    int count = (int)((float)cfg.count * s_ribbonBurstCount + 0.5f);
    if (count < 1) count = 1;
    if (count > RIBBON_BURST_MAX) count = RIBBON_BURST_MAX;

    float scale = cfg.scale * s_ribbonBurstScale;
    float lengthScale = cfg.lengthScale > 0.0f ? cfg.lengthScale : 1.0f;
    float widthScale = cfg.widthScale > 0.0f ? cfg.widthScale : 1.0f;
    float lifeScale = cfg.lifetimeScale > 0.0f ? cfg.lifetimeScale : 1.0f;
    float baseSpeed = cfg.speed > 0.0f ? cfg.speed : 6.5f;
    float swirlSpeed = cfg.swirlSpeed != 0.0f ? cfg.swirlSpeed : 5.5f;
    float gatherRadius = cfg.gatherRadius > 0.0f ? cfg.gatherRadius : 2.3f;
    float coneAngleDeg = cfg.coneAngleDeg > 0.0f ? cfg.coneAngleDeg : 180.0f;
    if (variant == VFX_RIBBON_BURST_FOUNTAIN && coneAngleDeg > 120.0f)
        coneAngleDeg = 46.0f;

    Vector3 axis = RibbonBurst_NormalizeOrUp(cfg.axis);
    int strandCount = VFX_TrailPresetStrandCount(preset);
    if (strandCount < 1) strandCount = 1;

    float terrainY = pos.y;
    bool hasTerrain = Wind_SampleTerrain(pos.x, pos.z, &terrainY);
    float floorY = hasTerrain ? terrainY + 0.08f : pos.y - 0.05f;

    for (int i = 0; i < count; ++i) {
        int strand = i % strandCount;
        Vector3 dir = RibbonBurst_SampleDirection(axis, coneAngleDeg);
        float speed = baseSpeed * Math_Mix(0.68f, 1.32f, Random01()) * scale;
        float length = Math_Mix(0.45f, 1.45f, Random01()) * scale * lengthScale;

        TrailConfig tc = {0};
        tc.type = TRAIL_TYPE_WISP;
        VFX_TrailConfigApplyStrandPreset(&tc, preset, strand, (VC_MaterialId)cfg.material);
        // Spherical 3D bursts need camera-facing ribbons so strands at any angle remain visible.
        tc.ribbonMode = RIBBON_CAMERA_FACING;

        const TrailRecipe *rec = tc.material.recipe;
        bool isProceduralStyle = (rec && rec->style > 0.5f);
        if (!isProceduralStyle) {
            // Preserve the 1:14 lens spark profile for WISP / MAIN / BACKDROP / WATER.
            tc.widthCurve = &s_ribbonBurstWidth;
            tc.alphaCurve = &s_ribbonBurstAlpha;
            float presetMul = (rec && rec->radiusDefault > 0.001f)
                                  ? Clamp(rec->radiusDefault / 0.12f, 0.85f, 1.85f)
                                  : 1.0f;
            tc.thick = length * RIBBON_BURST_ASPECT * (preset == TRAIL_PRESET_WISP ? 2.80f : 2.50f * presetMul) * widthScale;
            if (preset == TRAIL_PRESET_WISP) {
                tc.material.hdrGain = 1.85f;
                tc.material.bodyOpacity = 0.92f;
            }
        } else {
            float presetMul = (rec && rec->radiusDefault > 0.001f)
                                  ? Clamp(rec->radiusDefault / 0.22f, 0.65f, 1.75f)
                                  : 1.0f;
            float halfW = length * RIBBON_BURST_ASPECT * 2.5f * presetMul * widthScale;
            float maxHalfW = length * 0.26f;
            tc.thick = (halfW > maxHalfW) ? maxHalfW : halfW;
        }
        tc.len = length;
        tc.trailLength = RIBBON_BURST_NODES;
        tc.priority = VFX_PRIORITY_LOW;
        tc.ownerTag = RIBBON_BURST_TAG_BASE + (int)variant;

        bool isConverge = (variant == VFX_RIBBON_BURST_CONVERGE || variant == VFX_RIBBON_BURST_VORTEX_CONVERGE);
        bool isKinematic = (isConverge || variant == VFX_RIBBON_BURST_VORTEX_OUTWARD || variant == VFX_RIBBON_BURST_STATIC);
        float startRadius = 0.0f;

        if (isConverge) {
            if (dir.y < 0.0f && pos.y - gatherRadius * scale < floorY) {
                dir.y = fabsf(dir.y);
            }
            startRadius = gatherRadius * Math_Mix(0.75f, 1.25f, Random01()) * scale;
            tc.pos = Vector3Add(pos, Vector3Scale(dir, startRadius));
            tc.target = dir; // tail extends outward behind inward-moving head
            tc.vel = Vector3Scale(dir, -speed);
            tc.life = ((startRadius + length * 0.85f) / fmaxf(speed, 0.5f)) * lifeScale;
            tc.forceField = NULL;
            tc.onUpdate = RibbonBurst_OnStrandUpdate;
        } else if (variant == VFX_RIBBON_BURST_VORTEX_OUTWARD) {
            startRadius = 0.12f * scale;
            tc.pos = Vector3Add(pos, Vector3Scale(dir, startRadius));
            tc.target = Vector3Scale(dir, -1.0f);
            tc.vel = (Vector3){0.0f, 0.0f, 0.0f};
            tc.life = Math_Mix(0.45f, 0.72f, Random01()) * lifeScale;
            tc.forceField = NULL;
            tc.onUpdate = RibbonBurst_OnStrandUpdate;
        } else if (variant == VFX_RIBBON_BURST_FOUNTAIN) {
            tc.pos = pos;
            tc.target = Vector3Scale(dir, -1.0f);
            tc.vel = Vector3Scale(dir, speed * 1.15f);
            tc.life = Math_Mix(0.55f, 0.90f, Random01()) * lifeScale;
            tc.forceField = &s_ribbonBurstFountainField;
        } else if (variant == VFX_RIBBON_BURST_STATIC) {
            tc.pos = pos;
            tc.target = Vector3Scale(dir, -1.0f);
            tc.vel = (Vector3){0.0f, 0.0f, 0.0f};
            tc.life = Math_Mix(0.35f, 0.60f, Random01()) * lifeScale;
            tc.forceField = NULL;
        } else {
            // VFX_RIBBON_BURST_OUTWARD
            tc.pos = pos;
            tc.target = Vector3Scale(dir, -1.0f);
            tc.vel = Vector3Scale(dir, speed);
            tc.life = Math_Mix(0.35f, 0.60f, Random01()) * lifeScale;
            tc.forceField = &s_ribbonBurstOutwardField;
        }

        int id = SpawnTrailEntity(tc);
        if (id >= 0) {
            TrailEntity *ent = GetTrail(id);
            if (ent) {
                ent->axisOrigin = pos;
                ent->axisDir = axis;
                ent->orbitRadius = speed;
                ent->orbitSpeed = swirlSpeed;
                ent->frozen = isKinematic;

                if (variant == VFX_RIBBON_BURST_VORTEX_CONVERGE) {
                    float totalTwist = swirlSpeed * (length / fmaxf(speed, 0.5f)) * 0.55f;
                    for (int h = 0; h < ent->historyCount; h++) {
                        float u = (ent->historyCount > 1) ? (float)h / (float)(ent->historyCount - 1) : 0.0f;
                        float rNode = startRadius + u * length;
                        Vector3 spun = Vector3RotateByAxisAngle(dir, axis, -u * totalTwist);
                        ent->history[h] = Vector3Add(pos, Vector3Scale(spun, rNode));
                    }
                    ent->position = ent->history[0];
                }
            }
        }
    }
}

void VFX_ComposeRibbonBurstVariant(Vector3 pos, VC_MaterialId matId, float scale,
                                   float severity01, VFX_RibbonBurstVariant variant)
{
    RibbonBurst_Init();
    if (scale <= 0.0f) return;
    severity01 = severity01 < 0.0f ? 0.0f : (severity01 > 1.0f ? 1.0f : severity01);
    VFX_RibbonBurstConfig cfg = VFX_RibbonBurst_DefaultConfig();
    cfg.variant = variant;
    cfg.trailPreset = TRAIL_PRESET_WISP;
    cfg.material = (int)matId;
    cfg.count = 18 + (int)(severity01 * 10.0f);
    cfg.scale = scale;
    VFX_ComposeRibbonBurstEx(pos, &cfg);
}

void VFX_ComposeRibbonBurst(Vector3 pos, VC_MaterialId matId, float scale, float severity01)
{
    VFX_ComposeRibbonBurstVariant(pos, matId, scale, severity01, VFX_RIBBON_BURST_OUTWARD);
}
