// Local coordinates follow the rock through immediate-mode batching. rlgl
// transforms positions and normals to view space before they reach the shader.
typedef struct {
    Shader shader;
    int color;
    int accent;
    int response;
    int sun;
    int model;
    bool loaded;
    bool active;
    Color fallback;
} EarthStoneSurface;

static EarthStoneSurface s_earthStoneSurface;

static void EarthStone_Begin(Camera3D cam, Color color, Color accent, float ambient,
                             float polish, float mineral, float layering)
{
    EarthStoneSurface *surface = &s_earthStoneSurface;
    if (!surface->loaded) {
        surface->loaded = true;
        surface->shader = ResourceManager_LoadShader("core/shaders/earth_stone.vs",
                                                    "core/shaders/earth_stone.fs");
        if (surface->shader.id && surface->shader.id != rlGetShaderIdDefault()) {
            surface->color = GetShaderLocation(surface->shader, "u_stoneColor");
            surface->accent = GetShaderLocation(surface->shader, "u_mineralColor");
            surface->response = GetShaderLocation(surface->shader, "u_response");
            surface->sun = GetShaderLocation(surface->shader, "u_sunView");
            surface->model = GetShaderLocation(surface->shader, "matModel");
        }
    }
    surface->active = surface->shader.id && surface->shader.id != rlGetShaderIdDefault();
    surface->fallback = color;
    rlDrawRenderBatchActive();
    rlSetTexture(0);
    if (!surface->active) return;

    Matrix view = GetCameraMatrix(cam);
    view.m12 = view.m13 = view.m14 = 0.0f;
    Vector3 sun = Vector3Normalize(Vector3Transform(Vector3Negate(Environment_GetSunDirection()), view));
    Vector4 base = ColorNormalize(color);
    Vector4 tint = ColorNormalize(accent);
    Vector4 response = {ambient, polish, mineral, layering};
    BeginShaderMode(surface->shader);
    SetShaderValueMatrix(surface->shader, surface->model, MatrixIdentity());
    SetShaderValue(surface->shader, surface->color, &base, SHADER_UNIFORM_VEC4);
    SetShaderValue(surface->shader, surface->accent, &tint, SHADER_UNIFORM_VEC4);
    SetShaderValue(surface->shader, surface->response, &response, SHADER_UNIFORM_VEC4);
    SetShaderValue(surface->shader, surface->sun, &sun, SHADER_UNIFORM_VEC3);
}

static void EarthStone_End(void)
{
    rlDrawRenderBatchActive();
    if (s_earthStoneSurface.active) EndShaderMode();
    s_earthStoneSurface.active = false;
    rlColor4ub(255, 255, 255, 255);
}

static void EarthStone_Vertex(Vector3 position, Vector3 normal, Vector3 sample,
                              float surfaceValue)
{
    if (s_earthStoneSurface.active) {
        // RG stores local Y over ±8 metres. The shader decodes it before any
        // fragment interpolation. B stores baked surface variation or base AO.
        unsigned int y = (unsigned int)(Clamp((sample.y + 8.0f) / 16.0f, 0.0f, 1.0f) *
                                        65535.0f + 0.5f);
        rlColor4ub((unsigned char)(y >> 8), (unsigned char)y,
                   (unsigned char)(255.0f * Clamp(surfaceValue, 0.0f, 1.0f)), 255);
    } else {
        Color c = s_earthStoneSurface.fallback;
        rlColor4ub(c.r, c.g, c.b, c.a);
    }
    rlTexCoord2f(sample.x, sample.z);
    rlNormal3f(normal.x, normal.y, normal.z);
    rlVertex3f(position.x, position.y, position.z);
}

static void EarthStone_EmitFace(Vector3 a, Vector3 b, Vector3 c, float variation)
{
    Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a),
                                                    Vector3Subtract(c, a)));
    Vector3 offset = {variation, 0.0f, variation * 0.71f};
    EarthStone_Vertex(a, n, Vector3Add(a, offset), 0.82f);
    EarthStone_Vertex(b, n, Vector3Add(b, offset), 0.82f);
    EarthStone_Vertex(c, n, Vector3Add(c, offset), 0.82f);
}

static Shader s_earthFractureShader;

static Shader EarthFracture_Shader(void)
{
    if (!s_earthFractureShader.id)
        s_earthFractureShader = ResourceManager_LoadShader("core/shaders/earth_fracture.vs",
                                                          "core/shaders/earth_fracture.fs");
    return s_earthFractureShader;
}

static Shader EarthFracture_Begin(void)
{
    Shader shader = EarthFracture_Shader();
    rlDrawRenderBatchActive();
    rlSetTexture(0);
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    if (shader.id && shader.id != rlGetShaderIdDefault()) BeginShaderMode(shader);
    return shader;
}

static void EarthFracture_End(Shader shader)
{
    rlDrawRenderBatchActive();
    if (shader.id && shader.id != rlGetShaderIdDefault()) EndShaderMode();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}

static void EarthFracture_Vertex(Vector3 p, Color color, float across, float along)
{
    rlColor4ub(color.r, color.g, color.b, color.a);
    rlTexCoord2f(across, along);
    rlVertex3f(p.x, p.y, p.z);
}

static float EarthFracture_ReceiverY(float x, float z)
{
    float base = 0.0f;
    MapManager_SampleBaseHeight(x, z, NULL, &base);
    return base + VC_SeismicWave_GetGroundDisplacementAt(x, z);
}
