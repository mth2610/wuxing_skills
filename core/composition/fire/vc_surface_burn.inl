// One depth-projected char layer, upright flame tongues and rising sparks
// share a premultiplied batch. All resources are borrowed from ResourceManager.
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

// Back-facing quads match the projection box cull state. Red carries the
// animation phase, green the strength and blue selects fire, spark or surface.
static void Burn_EmitQuad(Vector3 bottom, Vector3 top, Vector3 side, float phase, float amount, unsigned char type)
{
    rlColor4ub((unsigned char)(phase * 255), (unsigned char)(amount * 255), type, 255);
    rlTexCoord2f(0,0); rlVertex3f(bottom.x-side.x, bottom.y-side.y, bottom.z-side.z);
    rlTexCoord2f(0,1); rlVertex3f(top.x-side.x, top.y-side.y, top.z-side.z);
    rlTexCoord2f(1,1); rlVertex3f(top.x+side.x, top.y+side.y, top.z+side.z);
    rlTexCoord2f(1,0); rlVertex3f(bottom.x+side.x, bottom.y+side.y, bottom.z+side.z);
}

static void Burn_EmitFire(const SurfaceBurn *b, Vector3 right, Vector3 up, float life)
{
    float height = b->cfg.flameHeight;
    if (height <= 0 || b->cfg.intensity <= 0) return;
    // Tip the tongues slightly towards screen-up so overhead views retain volume.
    Vector3 lift = Vector3Normalize(Vector3Add((Vector3){0,1,0}, Vector3Scale(up, 0.36f)));
    rlBegin(RL_QUADS);
    for (int i = 0; i < b->count; ++i) {
        const BurnSite *s = &b->sites[i];
        float age = b->time - s->arrival;
        if (age <= 0.0f) continue;
        float flame = Clamp(age * 6.0f, 0, 1) * life;
        float wave = sinf(s->phase * 43.0f + b->time * (5.0f + 3.2f * s->phase));
        float h = height * s->scale * flame * (0.94f + 0.20f * wave)
                * (1.0f - 0.55f * Clamp(age * 0.62f, 0, 1));
        Vector3 base = s->base;
        base.y += 0.012f;
        Vector3 tip = Vector3Add(base, Vector3Scale(lift, h));
        tip.x += (0.16f + 0.12f * wave) * h;
        Burn_EmitQuad(base, tip, Vector3Scale(right, h * 0.45f), s->phase, flame, 0);

        float flight = age * (0.82f + 0.36f * s->phase) + s->phase;
        flight -= floorf(flight);
        if (age < flight * 0.65f || flight > 0.93f) continue;
        Vector3 p = Vector3Add(base, Vector3Scale(lift, height * (0.35f + flight * 1.65f) * s->scale));
        p.x += height * flight * (0.42f + wave * 0.22f);
        p.z += height * flight * (s->phase - 0.5f) * 0.56f;
        Vector3 q = Vector3Add(p, Vector3Scale(lift, 0.025f + 0.07f * s->phase));
        q.x += 0.02f;
        Burn_EmitQuad(p, q, Vector3Scale(right, 0.012f + 0.013f * s->phase),
                      s->phase, flame * (1.0f - flight), 128);
    }
    rlEnd();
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
        rlCheckRenderBatchLimit(24 + 8 * b->count);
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
        Burn_EmitFire(b, right, up, life);
        rlDrawRenderBatchActive();
    }
    rlSetTexture(0);
    EndShaderMode();
    rlEnableDepthTest();
    rlSetCullFace(RL_CULL_FACE_BACK);
    VFXRender_EndDraw(&scope);
}
