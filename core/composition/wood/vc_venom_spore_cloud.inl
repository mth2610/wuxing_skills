// ── Wood Primary: Pooled Multi-Instance Venom Mist & Spore Cloud ────────────
// Dual-pass volumetric-shaded toxic cloud lobes (1 batched draw call per pass)
// paired with curling bioluminescent venom spore particles. Pool of 12 slots,
// independent of the 1-slot volumetric gas renderer.

#define VENOM_SPORE_MAX_INST  12
#define VENOM_SPORE_MAX_LOBES 11

typedef struct {
    bool active;
    Vector3 origin;
    Vector3 dir;
    VFX_VenomSporeConfig cfg;
    float elapsed;
    float duration;
    bool sporesEmitted;
} VC_VenomSporeInst;

typedef struct {
    Shader shader;
    int shadowColorLoc;
    int bodyColorLoc;
    int glowColorLoc;
    int motionLoc;
    int paramsLoc;
    bool attempted;
    bool loaded;
} VC_VenomSporeShader;

static VC_VenomSporeInst s_venomSpores[VENOM_SPORE_MAX_INST] = {0};
static VC_VenomSporeShader s_venomSporeShader = {0};
static VFX_VenomSporeConfig s_liveVenomSporeCfg;
static bool s_liveVenomSporeInit = false;
static float s_vsPrevPreviewT = 2.0f;

static float VenomSpore_Hash(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static bool VenomSpore_EnsureShader(void)
{
    if (s_venomSporeShader.attempted) return s_venomSporeShader.loaded;
    s_venomSporeShader.attempted = true;
    Shader sh = ResourceManager_LoadShader("core/shaders/venom_spore.vs", "core/shaders/venom_spore.fs");
    if (sh.id == 0 || sh.id == rlGetShaderIdDefault()) return false;
    s_venomSporeShader.shader = sh;
    s_venomSporeShader.shadowColorLoc = GetShaderLocation(sh, "u_shadowColor");
    s_venomSporeShader.bodyColorLoc   = GetShaderLocation(sh, "u_bodyColor");
    s_venomSporeShader.glowColorLoc   = GetShaderLocation(sh, "u_glowColor");
    s_venomSporeShader.motionLoc      = GetShaderLocation(sh, "u_motion");
    s_venomSporeShader.paramsLoc      = GetShaderLocation(sh, "u_params");
    s_venomSporeShader.loaded = true;
    return true;
}

VFX_VenomSporeConfig VFX_VenomSpore_DefaultConfig(void)
{
    return (VFX_VenomSporeConfig){
        .radius = 1.65f,
        .lobeCount = 9,
        .sporeCount = 22,
        .density = 1.12f,
        .emissionGain = 2.35f,
        .swirlSpeed = 0.85f,
        .directionalBias = 0.35f,
        .seed = 4.29f
    };
}

VFX_VenomSporeConfig *VFX_VenomSpore_GetLiveConfig(void)
{
    if (!s_liveVenomSporeInit) {
        s_liveVenomSporeCfg = VFX_VenomSpore_DefaultConfig();
        s_liveVenomSporeInit = true;
    }
    return &s_liveVenomSporeCfg;
}

int VFX_VenomSpore_GetParams(void *cfgPtr, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfgPtr || !outParams || maxParams <= 0) return 0;
    VFX_VenomSporeConfig *c = (VFX_VenomSporeConfig *)cfgPtr;
    int n = 0;
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Radius", .group = "Spore Cloud", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->radius, .minFloat = 0.5f, .maxFloat = 4.5f, .stepFloat = 0.1f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Lobes", .group = "Spore Cloud", .type = VFX_PARAM_INT,
            .valPtr = &c->lobeCount, .minInt = 3, .maxInt = VENOM_SPORE_MAX_LOBES, .stepFloat = 1.0f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Spores", .group = "Spore Cloud", .type = VFX_PARAM_INT,
            .valPtr = &c->sporeCount, .minInt = 0, .maxInt = 48, .stepFloat = 2.0f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Density", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->density, .minFloat = 0.25f, .maxFloat = 2.0f, .stepFloat = 0.05f
        };
    }
    if (n < maxParams) {
        outParams[n++] = (VFX_ParamDef){
            .name = "Emission", .group = "Style", .type = VFX_PARAM_FLOAT,
            .valPtr = &c->emissionGain, .minFloat = 0.0f, .maxFloat = 4.0f, .stepFloat = 0.1f
        };
    }
    return n;
}

static void VenomSpore_EmitParticles(Vector3 origin, Vector3 dir, const VFX_VenomSporeConfig *cfg)
{
    if (!cfg || cfg->sporeCount <= 0) return;
    const VFX_ElementMaterial *mat = VFX_Material(VC_MAT_POISON);

    Vector3 flatDir = { dir.x, 0.0f, dir.z };
    if (cfg->directionalBias > 0.35f && Vector3LengthSqr(flatDir) > 1e-5f) {
        /* Focused forward cone of glittering poison pollen/spores strictly along strike direction */
        Vector3 fwd = Vector3Normalize(flatDir);
        Vector3 right = { -fwd.z, 0.0f, fwd.x };
        unsigned int seedBase = (unsigned int)(fabsf(cfg->seed) * 1000.0f) + 91u;
        int n = cfg->sporeCount > 48 ? 48 : cfg->sporeCount;
        for (int i = 0; i < n; i++) {
            float h0 = VenomSpore_Hash(seedBase + (unsigned int)i * 37u);
            float h1 = VenomSpore_Hash(seedBase + (unsigned int)i * 79u + 13u);
            float h2 = VenomSpore_Hash(seedBase + (unsigned int)i * 127u + 29u);
            float h3 = VenomSpore_Hash(seedBase + (unsigned int)i * 173u + 41u);

            float spreadAng = (h0 - 0.5f) * 2.0f * (26.0f * DEG2RAD);
            float pitch = (-0.10f + 0.36f * h1);
            Vector3 jetDir = Vector3Normalize(Vector3Add(
                Vector3Add(Vector3Scale(fwd, cosf(spreadAng)), Vector3Scale(right, sinf(spreadAng))),
                (Vector3){ 0.0f, pitch, 0.0f }));
            float speed = (1.55f + 2.85f * h2) * Clamp(cfg->radius, 0.65f, 2.2f);
            Vector3 spawnPos = Vector3Add(origin, Vector3Add(
                Vector3Scale(fwd, 0.08f + 0.34f * h3 * cfg->radius),
                Vector3Scale(right, (h0 - 0.5f) * 0.28f * cfg->radius)));
            spawnPos.y += (h1 - 0.35f) * 0.24f;
            if (spawnPos.y < 0.10f) spawnPos.y = 0.10f;

            SpawnParticle((ParticleConfig){
                .position = spawnPos,
                .velocity = Vector3Scale(jetDir, speed),
                .radius = 0.028f + 0.036f * h3,
                .lifetime = 0.38f + 0.36f * h1,
                .colorStart = mat->glow,
                .colorEnd = (Color){ 14, 52, 26, 0 },
                .render = {
                    .blendMode = VFX_BLEND_PREMULTIPLIED,
                    .unlit = 1,
                    .emissiveBoost = 1.95f
                }
            });
        }
        return;
    }

    ParticleRadialBurstConfig burst = {0};
    burst.countMin = cfg->sporeCount;
    burst.countMax = cfg->sporeCount;
    burst.speedMin = 0.75f * cfg->radius;
    burst.speedMax = 2.15f * cfg->radius;
    burst.radiusMin = 0.032f;
    burst.radiusMax = 0.068f;
    burst.lifetimeMin = 0.65f;
    burst.lifetimeMax = 1.25f;
    burst.pitchRange = 0.75f;
    burst.upwardBias = 0.85f;
    burst.gradient = mat->grad;
    burst.forceField = mat->fld;
    burst.colorStart = mat->glow;
    burst.colorEnd = (Color){ 12, 42, 24, 0 };
    burst.render.emissiveBoost = 1.85f;
    burst.render.unlit = 1;
    burst.render.blendMode = VFX_BLEND_PREMULTIPLIED;
    Vector3 spawnPos = Vector3Add(origin, Vector3Scale(dir, cfg->radius * 0.18f * cfg->directionalBias));
    if (spawnPos.y < 0.08f) spawnPos.y = 0.08f;
    ParticleSystem_SpawnRadialBurst(spawnPos, 1.0f, &burst);
}

static void VenomSpore_DrawInternal(Vector3 origin, Vector3 dir, float t01, float ageSec,
                                    const VFX_VenomSporeConfig *cfgPtr, Camera3D cam)
{
    VFX_VenomSporeConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomSpore_DefaultConfig();
    if (t01 < 0.0f) t01 = 0.0f;
    if (t01 > 1.0f) t01 = 1.0f;
    int lobes = cfg.lobeCount;
    if (lobes < 3) lobes = 3;
    if (lobes > VENOM_SPORE_MAX_LOBES) lobes = VENOM_SPORE_MAX_LOBES;
    float radius = cfg.radius > 0.3f ? cfg.radius : 0.3f;

    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 1.0f, 0.0f };
    Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 camRight = Vector3Normalize(Vector3CrossProduct(camFwd, cam.up));
    if (Vector3LengthSqr(camRight) < 1e-5f) camRight = (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 camUp = Vector3Normalize(Vector3CrossProduct(camRight, camFwd));

    float expand = 1.0f - expf(-t01 * 4.2f);
    float erode = Clamp((t01 - 0.50f) / 0.50f, 0.0f, 1.0f);
    unsigned int seedBase = (unsigned int)(fabsf(cfg.seed) * 1000.0f) + 17u;

    // Unified Five-Venom dark carrier + malachite body + bioluminescent chartreuse rim
    Vector3 shadowCol = { 0.018f, 0.055f, 0.036f };
    Vector3 bodyCol   = { 0.105f, 0.430f, 0.178f };
    Vector3 glowCol   = { 0.520f, 1.000f, 0.390f };

    bool hasShader = VenomSpore_EnsureShader();
    int passCount = (hasShader && cfg.emissionGain > 0.001f) ? 2 : 1;

    for (int pass = 0; pass < passCount; pass++) {
        VFXRenderScope scope = VFXRender_BeginDraw(
            pass == 0 ? VFX_RENDER_PASS_BODY : VFX_RENDER_PASS_EMISSION,
            pass == 0 ? VFX_SURFACE_ALPHA : VFX_SURFACE_PREMULTIPLIED,
            false);
        rlDrawRenderBatchActive();
        rlDisableBackfaceCulling();
        rlDrawRenderBatchActive();

        if (hasShader) {
            SkillManager_BeginShader(s_venomSporeShader.shader);
            float sh[3] = { shadowCol.x, shadowCol.y, shadowCol.z };
            float bd[3] = { bodyCol.x,   bodyCol.y,   bodyCol.z };
            float gl[3] = { glowCol.x,   glowCol.y,   glowCol.z };
            float mot[4] = { t01, ageSec, cfg.swirlSpeed, erode };
            float prm[4] = { cfg.density, cfg.emissionGain, cfg.seed, (float)pass };
            if (s_venomSporeShader.shadowColorLoc >= 0) SetShaderValue(s_venomSporeShader.shader, s_venomSporeShader.shadowColorLoc, sh, SHADER_UNIFORM_VEC3);
            if (s_venomSporeShader.bodyColorLoc >= 0)   SetShaderValue(s_venomSporeShader.shader, s_venomSporeShader.bodyColorLoc,   bd, SHADER_UNIFORM_VEC3);
            if (s_venomSporeShader.glowColorLoc >= 0)   SetShaderValue(s_venomSporeShader.shader, s_venomSporeShader.glowColorLoc,   gl, SHADER_UNIFORM_VEC3);
            if (s_venomSporeShader.motionLoc >= 0)      SetShaderValue(s_venomSporeShader.shader, s_venomSporeShader.motionLoc,      mot, SHADER_UNIFORM_VEC4);
            if (s_venomSporeShader.paramsLoc >= 0)      SetShaderValue(s_venomSporeShader.shader, s_venomSporeShader.paramsLoc,      prm, SHADER_UNIFORM_VEC4);
        }

        rlSetTexture(0);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(255, 255, 255, 255);
        rlNormal3f(-camFwd.x, -camFwd.y, -camFwd.z);

        Vector3 flatFwd = { fwd.x, 0.0f, fwd.z };
        bool isDirectionalCone = (cfg.directionalBias > 0.55f && Vector3LengthSqr(flatFwd) > 1e-5f);
        Vector3 coneFwd = isDirectionalCone ? Vector3Normalize(flatFwd) : fwd;
        Vector3 coneRight = { -coneFwd.z, 0.0f, coneFwd.x };

        for (int i = 0; i < lobes; i++) {
            float h0 = VenomSpore_Hash(seedBase + (unsigned int)i * 31u);
            float h1 = VenomSpore_Hash(seedBase + (unsigned int)i * 73u + 7u);
            float h2 = VenomSpore_Hash(seedBase + (unsigned int)i * 113u + 19u);

            Vector3 offset;
            float halfSize;
            if (isDirectionalCone) {
                /* Forward billowing poison smoke jet strictly along strike direction */
                float frac = (float)i / (float)(lobes > 1 ? (lobes - 1) : 1);
                float fwdDist = (0.14f + 1.18f * frac) * radius * expand;
                float sideSpread = (h0 - 0.5f) * 2.0f * (0.14f + 0.38f * frac) * radius * expand;
                float liftY = (h2 - 0.35f) * (0.18f + 0.24f * frac) * radius + 0.18f * t01;
                offset = Vector3Add(Vector3Scale(coneFwd, fwdDist), Vector3Scale(coneRight, sideSpread));
                offset.y += liftY;
                halfSize = radius * (0.26f + 0.28f * frac + 0.10f * h1) * (0.58f + 0.55f * expand);
            } else {
                float angle = ((float)i / (float)lobes) * (2.0f * PI) + h0 * 0.65f;
                float radialDist = (i == 0 ? 0.08f : (0.32f + 0.54f * h1)) * radius * expand;
                float liftY = (0.14f + 0.36f * h2) * radius * (0.35f + 0.65f * expand) + 0.22f * t01;
                offset = (Vector3){
                    cosf(angle) * radialDist,
                    liftY,
                    sinf(angle) * radialDist
                };
                offset = Vector3Add(offset, Vector3Scale(fwd, radius * 0.55f * cfg.directionalBias * expand * (0.4f + 0.6f * h1)));
                halfSize = radius * (i == 0 ? 0.58f : (0.34f + 0.22f * h2)) * (0.55f + 0.65f * expand);
            }
            Vector3 center = Vector3Add(origin, offset);

            float gY = VFX_GroundHeightFromMap(center.x, center.z, NULL);
            if (gY > -1000.0f && center.y < gY + 0.24f) center.y = gY + 0.24f;
            Vector3 rx = Vector3Scale(camRight, halfSize);
            Vector3 uy = Vector3Scale(camUp, halfSize);

            Vector3 v0 = Vector3Subtract(Vector3Subtract(center, rx), uy);
            Vector3 v1 = Vector3Subtract(Vector3Add(center, rx), uy);
            Vector3 v2 = Vector3Add(Vector3Add(center, rx), uy);
            Vector3 v3 = Vector3Add(Vector3Subtract(center, rx), uy);

            float uBase = (float)i * 2.0f;
            rlTexCoord2f(uBase + 0.0f, 0.0f); rlVertex3f(v0.x, v0.y, v0.z);
            rlTexCoord2f(uBase + 1.0f, 0.0f); rlVertex3f(v1.x, v1.y, v1.z);
            rlTexCoord2f(uBase + 1.0f, 1.0f); rlVertex3f(v2.x, v2.y, v2.z);

            rlTexCoord2f(uBase + 0.0f, 0.0f); rlVertex3f(v0.x, v0.y, v0.z);
            rlTexCoord2f(uBase + 1.0f, 1.0f); rlVertex3f(v2.x, v2.y, v2.z);
            rlTexCoord2f(uBase + 0.0f, 1.0f); rlVertex3f(v3.x, v3.y, v3.z);
        }

        rlEnd();
        rlDrawRenderBatchActive();

        if (hasShader) SkillManager_EndShader();
        rlEnableBackfaceCulling();
        rlDrawRenderBatchActive();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeVenomSporeCloudEx(Vector3 origin, Vector3 dir, float t01,
                                  const VFX_VenomSporeConfig *cfgPtr)
{
    VFX_VenomSporeConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomSpore_DefaultConfig();
    if (t01 < s_vsPrevPreviewT && t01 < 0.15f) {
        VenomSpore_EmitParticles(origin, dir, &cfg);
    }
    s_vsPrevPreviewT = t01;
    VenomSpore_DrawInternal(origin, dir, t01, t01 * 1.4f, &cfg, camera);
}

void VFX_ComposeVenomSporeCloud(Vector3 origin, Vector3 dir, float radius, float t01)
{
    VFX_VenomSporeConfig cfg = VFX_VenomSpore_DefaultConfig();
    cfg.radius = radius;
    VFX_ComposeVenomSporeCloudEx(origin, dir, t01, &cfg);
}

int VFX_VenomSporeCloud_SpawnEx(Vector3 origin, Vector3 dir,
                                const VFX_VenomSporeConfig *cfgPtr, float duration)
{
    int slot = -1;
    float oldestT = -1.0f;
    for (int i = 0; i < VENOM_SPORE_MAX_INST; i++) {
        if (!s_venomSpores[i].active) { slot = i; break; }
        float t = s_venomSpores[i].duration > 0.0f ? (s_venomSpores[i].elapsed / s_venomSpores[i].duration) : 1.0f;
        if (t > oldestT) { oldestT = t; slot = i; }
    }
    if (slot < 0) return -1;
    VFX_VenomSporeConfig cfg = cfgPtr ? *cfgPtr : VFX_VenomSpore_DefaultConfig();
    Vector3 fwd = (Vector3LengthSqr(dir) > 1e-6f) ? Vector3Normalize(dir) : (Vector3){ 0.0f, 1.0f, 0.0f };
    s_venomSpores[slot] = (VC_VenomSporeInst){
        .active = true,
        .origin = origin,
        .dir = fwd,
        .cfg = cfg,
        .elapsed = 0.0f,
        .duration = duration > 0.08f ? duration : 0.95f,
        .sporesEmitted = true
    };
    VenomSpore_EmitParticles(origin, fwd, &cfg);
    return slot;
}

void VFX_VenomSporeCloud_Kill(int handle)
{
    if (handle >= 0 && handle < VENOM_SPORE_MAX_INST) s_venomSpores[handle].active = false;
}

static void VC_VenomSporeCloud_Update(float dt)
{
    if (!(dt > 0.0f)) return;
    for (int i = 0; i < VENOM_SPORE_MAX_INST; i++) {
        if (!s_venomSpores[i].active) continue;
        s_venomSpores[i].elapsed += dt;
        if (s_venomSpores[i].elapsed >= s_venomSpores[i].duration) {
            s_venomSpores[i].active = false;
        }
    }
}

static void VC_VenomSporeCloud_Draw3D(Camera3D camera)
{
    for (int i = 0; i < VENOM_SPORE_MAX_INST; i++) {
        if (!s_venomSpores[i].active) continue;
        float t01 = s_venomSpores[i].duration > 0.0f
            ? (s_venomSpores[i].elapsed / s_venomSpores[i].duration) : 1.0f;
        VenomSpore_DrawInternal(s_venomSpores[i].origin, s_venomSpores[i].dir,
                                t01, s_venomSpores[i].elapsed, &s_venomSpores[i].cfg, camera);
    }
}
