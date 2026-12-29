// Project the char layer first. Guided Fire particles render over it once
// the opaque scene and the model projection have both been resolved.
#include "surface_burn_field.inl"
#include "core/composition/common/vc_surface_projection.inl"

static struct {
    Shader shader;
    Texture2D noise;
    bool tried;
    int scene, depth, camera, right, up, forward, screen;
    int origin, bounds, timing, heat, heights[4];
} s_burnFx;

static void SurfaceBurn_EnsureResources(void)
{
    if (s_burnFx.tried) return;
    s_burnFx.tried = true;
    FVol_EnsureFlameDynamics();
    FVol_EnsureProceduralNoise();
    (void)FVol_RampLUT(VC_MAT_FIRE);
    Shader sh = ResourceManager_LoadShader("core/shaders/surface_burn.vs", "core/shaders/surface_burn.fs");
    if (!sh.id || sh.id == rlGetShaderIdDefault()) return;
    s_burnFx.noise = ResourceManager_LoadTextureVariant("assets/textures/earth_crack_noise.png",
                                                       true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT);
    s_burnFx.shader = sh;
    s_burnFx.scene = GetShaderLocation(sh, "u_scene");
    s_burnFx.depth = GetShaderLocation(sh, "u_depth");
    s_burnFx.camera = GetShaderLocation(sh, "u_camera");
    s_burnFx.right = GetShaderLocation(sh, "u_right");
    s_burnFx.up = GetShaderLocation(sh, "u_up");
    s_burnFx.forward = GetShaderLocation(sh, "u_forward");
    s_burnFx.screen = GetShaderLocation(sh, "u_screen");
    s_burnFx.origin = GetShaderLocation(sh, "u_origin");
    s_burnFx.bounds = GetShaderLocation(sh, "u_bounds");
    s_burnFx.timing = GetShaderLocation(sh, "u_timing");
    s_burnFx.heat = GetShaderLocation(sh, "u_heat");
    s_burnFx.heights[0] = GetShaderLocation(sh, "u_ground0");
    s_burnFx.heights[1] = GetShaderLocation(sh, "u_ground1");
    s_burnFx.heights[2] = GetShaderLocation(sh, "u_ground2");
    s_burnFx.heights[3] = GetShaderLocation(sh, "u_ground3");
}

Shader VFX_Compose_GetSurfaceBurnShader(void) { return s_burnFx.shader; }

static void Burn_EmitGuided(SurfaceBurn *b, float dt)
{
    SurfaceBurn_EnsureResources();
    if (!s_fvolProceduralNoiseTex.id || !s_burnFx.shader.id) return;
    float end = b->cfg.spreadDuration + b->cfg.holdDuration + b->cfg.fadeDuration;
    float remaining = end - b->time;
    if (remaining < 0.08f) return;
    float fade = Clamp(remaining / b->cfg.fadeDuration, 0, 1);
    float height = b->cfg.flameHeight;
    float life = fminf(0.74f, remaining * 0.82f);
    int casts = VC_SurfaceBurn_GetActiveCount();
    float tier = GfxQuality_Get() >= GFX_HIGH ? 1.0f : GfxQuality_Get() == GFX_MED ? 0.74f : 0.52f;
    float rate = tier * fminf(6.2f, 515.0f / (casts * b->count)) * fade;
    VFX_FireConfig fire = {0};
    VFX_Fire_ApplyPreset(&fire, VFX_FIRE_PRESET_CAMPFIRE);
    fire.riseMultiplier = 1.58f;
    fire.distortion = 0.40f;
    fire.softness = 0.50f;
    fire.emissiveBoost = 1.0f;
    fire.intensity = 2.32f * b->cfg.intensity;
    Vector3 wind = Wind_EvaluateVelocity(b->center, TimeFX_Elapsed());
    float speed = Vector3Length(wind);
    for (int i = 0; i < b->count; ++i) {
        BurnSite *site = &b->sites[i];
        int n = Burn_SiteBirths(site, b->time, dt, rate);
        if (!n) continue;
        float age = b->time - site->arrival;
        float scale = height * site->scale * (1.0f - 0.30f * Clamp(age * 0.67f, 0, 1)) * fade;
        fire.particleRadius = 0.76f * scale;
        fire.sourceRadius = fminf(0.20f * b->width, 0.39f * scale);
        Vector3 root = site->base;
        root.y += 0.29f * fire.particleRadius;
        FVol_EmitGuidedParticles(root, &fire, NULL, wind, speed, life, n, &b->sequence, b->id);
    }
}

static void VC_SurfaceBurn_DrawRefraction(Camera3D cam)
{
    if (!VC_SurfaceBurn_GetActiveCount()) return;
    SurfaceBurn_EnsureResources();
    Shader sh = s_burnFx.shader;
    if (!sh.id || !s_burnFx.noise.id) return;
    Texture2D depth = SceneTargets_GetCurrentDepthTexture();
    Texture2D scene = SceneTargets_GetSceneSnapshotTexture();
    const char *background = getenv("WUXING_VFX_BG");
    bool plane = background && background[0];
    if (!depth.id && !plane) return;
    float screen[4] = { (float)SceneTargets_GetWidth(), (float)SceneTargets_GetHeight(),
                        plane ? 1.0f : 0.0f, scene.id ? 1.0f : 0.0f };
    Vector3 forward = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, cam.up));
    if (Vector3LengthSqr(right) < 0.1f) right = (Vector3){1,0,0};
    Vector3 up = Vector3Normalize(Vector3CrossProduct(right, forward));

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlEnableBackfaceCulling();
    rlSetCullFace(RL_CULL_FACE_FRONT);
    rlDisableDepthTest();
    BeginShaderMode(sh);
    SetShaderValue(sh, s_burnFx.camera, &cam.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, s_burnFx.forward, &forward, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, s_burnFx.right, &right, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, s_burnFx.up, &up, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, s_burnFx.screen, screen, SHADER_UNIFORM_VEC4);

    for (int i = 0; i < VC_BURN_CAPACITY; ++i) {
        const SurfaceBurn *b = &s_burns[i];
        if (!b->id) continue;
        const VFX_SurfaceBurnConfig *cfg = &b->cfg;
        float fade = Clamp((b->time - cfg->spreadDuration - cfg->holdDuration) / cfg->fadeDuration, 0, 1);
        float life = 1.0f - fade * fade * (3.0f - 2.0f * fade);
        float origin[] = {b->center.x, b->center.z, b->axisU.x, b->axisU.z};
        float bounds[] = {b->halfU, b->halfV, b->length, b->width};
        float timing[] = {b->time, cfg->spreadDuration, life, b->phase};
        float heat[] = {cfg->climbHeight, 1.0f / cfg->climbSpeed, cfg->intensity, cfg->source.y};
        rlCheckRenderBatchLimit(24);
        SetShaderValueTexture(sh, s_burnFx.depth, depth.id ? depth : s_burnFx.noise);
        SetShaderValueTexture(sh, s_burnFx.scene, scene.id ? scene : s_burnFx.noise);
        SetShaderValue(sh, s_burnFx.origin, origin, SHADER_UNIFORM_VEC4);
        SetShaderValue(sh, s_burnFx.bounds, bounds, SHADER_UNIFORM_VEC4);
        SetShaderValue(sh, s_burnFx.timing, timing, SHADER_UNIFORM_VEC4);
        SetShaderValue(sh, s_burnFx.heat, heat, SHADER_UNIFORM_VEC4);
        for (int row = 0; row < 4; ++row)
            SetShaderValue(sh, s_burnFx.heights[row], b->heights[row], SHADER_UNIFORM_VEC4);
        rlSetTexture(s_burnFx.noise.id);
        VC_EmitSurfaceBox(b->center.x, b->center.z, b->axisU, b->axisV, b->halfU, b->halfV,
                          b->minY - 0.5f, b->maxY + cfg->climbHeight + 0.25f);
        rlDrawRenderBatchActive();
    }
    rlSetTexture(0);
    EndShaderMode();
    rlEnableDepthTest();
    rlSetCullFace(RL_CULL_FACE_BACK);
    VFXRender_EndDraw(&scope);
}
