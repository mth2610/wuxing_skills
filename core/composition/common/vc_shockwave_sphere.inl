// Transient pressure shell. Reuses Shield Shell's DrawCoreSphere geometry
// with its own object-space deformation, palette and lifetime.
typedef struct {
    Shader shader;
    int wave, variant, primary, highlight, shadow, detail, layer;
} ShockwaveSphereShader;

static ShockwaveSphereShader s_shockwaveSphere;

static void ShockwaveSphere_InitShader(void)
{
    ShockwaveSphereShader *s = &s_shockwaveSphere;
    if (s->shader.id != 0) return;
    s->shader = ResourceManager_LoadShader("core/shaders/shockwave_sphere.vs",
                                          "core/shaders/shockwave_sphere.fs");
    if (s->shader.id == 0) return;
    s->wave      = GetShaderLocation(s->shader, "u_wave");
    s->variant   = GetShaderLocation(s->shader, "u_variant");
    s->primary   = GetShaderLocation(s->shader, "u_primary");
    s->highlight = GetShaderLocation(s->shader, "u_highlight");
    s->shadow    = GetShaderLocation(s->shader, "u_shadow");
    s->detail    = GetShaderLocation(s->shader, "u_detail");
    s->layer     = GetShaderLocation(s->shader, "u_layer");
}

VFX_ShockwaveSphereDesc VFX_ShockwaveSphere_DefaultDesc(VFX_ShockwaveVariant variant)
{
    return (VFX_ShockwaveSphereDesc){.variant = Shockwave_ValidateVariant(variant), .intensity = 1.0f};
}

int VFX_ShockwaveSphere_GetParams(VFX_ShockwaveSphereDesc *cfg, VFX_ParamDef *out, int max)
{
    return cfg ? Shockwave_PresetParams(&cfg->variant, &cfg->intensity, "Shockwave Sphere", out, max) : 0;
}

void VFX_ComposeShockwaveSphereEx(Vector3 center, VC_MaterialId mat, float radius, float t01,
                                  const VFX_ShockwaveSphereDesc *desc)
{
    if (!(t01 > 0.0f && t01 < 1.0f)) return;
    if (!(radius > 0.0f)) radius = 1.5f;
    ShockwaveSphere_InitShader();
    const ShockwaveSphereShader *s = &s_shockwaveSphere;
    Shader shader = s->shader;
    if (shader.id == 0 || s->wave < 0 || s->layer < 0) return;

    VFX_ShockwaveSphereDesc d = desc ? *desc : VFX_ShockwaveSphere_DefaultDesc(VFX_SHOCKWAVE_SWORD_QI);
    int variant = Shockwave_ValidateVariant(d.variant);
    ShockwaveStyle style = Shockwave_GetStyle((VFX_ShockwaveVariant)variant, mat);
    float shellRadius = radius * (0.036f + 0.964f * Shockwave_Front(t01, false));
    Vector4 wave = {t01, Shockwave_Seed(center, d.seed), style.swirl, shellRadius};
    Vector2 detail = {d.intensity > 0.01f ? d.intensity : 1.0f, style.seconds};
    int quality = GfxQuality_Get();
    int rings = quality >= GFX_HIGH ? 30 : (quality >= GFX_MED ? 22 : 14);
    int slices = quality >= GFX_HIGH ? 44 : (quality >= GFX_MED ? 32 : 20);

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
        SetShaderValue(shader, s->detail, &detail, SHADER_UNIFORM_VEC2);
        SetShaderValue(shader, s->layer, &pass, SHADER_UNIFORM_INT);
        DrawCoreSphere(center, shellRadius, rings, slices, WHITE);
        rlDrawRenderBatchActive();

        if (pass == 1 && t01 < 0.26f) {
            const int core = 2;
            float burstRadius = radius * (0.028f + 0.38f * powf(t01 / 0.26f, 0.6f));
            SetShaderValue(shader, s->layer, &core, SHADER_UNIFORM_INT);
            DrawCoreSphere(center, burstRadius, 12, 18, WHITE);
            rlDrawRenderBatchActive();
        }
        SkillManager_EndShader();
        VFXRender_EndDraw(&scope);
    }
}

void VFX_ComposeShockwaveSphere(Vector3 center, VC_MaterialId mat, float radius, float t01)
{
    VFX_ComposeShockwaveSphereEx(center, mat, radius, t01, NULL);
}
