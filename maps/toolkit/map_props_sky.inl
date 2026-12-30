#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
extern unsigned int rlvkLoadTexture2DMips(int width, int height, int format, int mipmaps) __attribute__((weak));
extern void rlvkBindComputeStorageImage(unsigned int slot, unsigned int texId, int mipLevel, bool layered) __attribute__((weak));
extern void rlvkMemoryBarrierImage(unsigned int texId, bool toShaderRead) __attribute__((weak));
extern bool rlvkFormatSupportsStorageImage(int rlFormat) __attribute__((weak));
#endif

static unsigned int s_skyBakeComp = 0;
static bool s_skyBakeTried = false;
static int s_skyBakeLocSun = -1, s_skyBakeLocSky = -1, s_skyBakeLocHaze = -1;
static int s_skyBakeLocColor = -1, s_skyBakeLocParams = -1, s_skyBakeLocSize = -1;

static void MapProp_EnsureSkyBakeCompute(void)
{
    if (s_skyBakeTried)
        return;
    s_skyBakeTried = true;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    if (!rlvkLoadTexture2DMips || !rlvkBindComputeStorageImage || !rlvkMemoryBarrierImage)
        return;
    if (rlvkFormatSupportsStorageImage &&
        !rlvkFormatSupportsStorageImage(RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16))
        return;
    char *code = LoadFileText("maps/toolkit/shaders/sky_bake.comp");
    if (!code)
        return;
    unsigned int cs = rlLoadShader(code, RL_COMPUTE_SHADER);
    UnloadFileText(code);
    if (!cs)
        return;
    s_skyBakeComp = rlLoadShaderProgramCompute(cs);
    if (s_skyBakeComp != 0)
    {
        s_skyBakeLocSun    = rlGetLocationUniform(s_skyBakeComp, "u_sunDirection");
        s_skyBakeLocSky    = rlGetLocationUniform(s_skyBakeComp, "u_skyAmbient");
        s_skyBakeLocHaze   = rlGetLocationUniform(s_skyBakeComp, "u_hazeColor");
        s_skyBakeLocColor  = rlGetLocationUniform(s_skyBakeComp, "u_sunColor");
        s_skyBakeLocParams = rlGetLocationUniform(s_skyBakeComp, "u_skyParams");
        s_skyBakeLocSize   = rlGetLocationUniform(s_skyBakeComp, "u_outSize");
    }
#endif
}

// An indexed enclosing cube supplies continuous world-space view rays.
// The vertex shader places it at far depth; opaque scenery rejects its pixels.
MapSkyDome MapProp_CreateSkyDome(void)
{
    MapSkyDome sky = {0};
    Mesh mesh = {0};
    static const float corners[24] = {
        -1.0f, -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f,
        -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f};
    static const unsigned short triangles[36] = {
        0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7,
        0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5,
        3, 7, 6, 3, 6, 2, 0, 1, 5, 0, 5, 4};
    mesh.vertexCount = 8;
    mesh.triangleCount = 12;
    mesh.vertices = MemAlloc(sizeof(corners));
    mesh.normals = MemAlloc(sizeof(corners));
    mesh.texcoords = MemAlloc(8 * 2 * sizeof(float));
    mesh.indices = MemAlloc(sizeof(triangles));
    if (!mesh.vertices || !mesh.normals || !mesh.texcoords || !mesh.indices)
    {
        if (mesh.vertices)
            MemFree(mesh.vertices);
        if (mesh.normals)
            MemFree(mesh.normals);
        if (mesh.texcoords)
            MemFree(mesh.texcoords);
        if (mesh.indices)
            MemFree(mesh.indices);
        return sky;
    }
    memcpy(mesh.vertices, corners, sizeof(corners));
    memcpy(mesh.normals, corners, sizeof(corners));
    memset(mesh.texcoords, 0, 8 * 2 * sizeof(float));
    memcpy(mesh.indices, triangles, sizeof(triangles));
    UploadMesh(&mesh, false);

    sky.model = LoadModelFromMesh(mesh);
    sky.shader = ResourceManager_LoadShader("maps/toolkit/shaders/sky_dome.vs",
                                            "maps/toolkit/shaders/sky_dome.fs");
    if (sky.shader.id != 0 && sky.shader.locs != NULL)
    {
        sky.shader.locs[SHADER_LOC_VERTEX_POSITION] =
            GetShaderLocationAttrib(sky.shader, "vertexPosition");
        sky.shader.locs[SHADER_LOC_MATRIX_MVP] =
            GetShaderLocation(sky.shader, "mvp");
        sky.shader.locs[SHADER_LOC_MATRIX_MODEL] =
            GetShaderLocation(sky.shader, "matModel");
    }
    sky.sunLoc = GetShaderLocation(sky.shader, "u_sunDirection");
    sky.skyLoc = GetShaderLocation(sky.shader, "u_skyAmbient");
    sky.hazeLoc = GetShaderLocation(sky.shader, "u_hazeColor");
    sky.colorLoc = GetShaderLocation(sky.shader, "u_sunColor");
    sky.nightLoc = GetShaderLocation(sky.shader, "u_nightFactor");
    sky.moonLoc = GetShaderLocation(sky.shader, "u_moonVisibility");
    sky.cumulusLoc = GetShaderLocation(sky.shader, "u_cumulus");
    sky.hasSkyLutLoc = GetShaderLocation(sky.shader, "u_hasSkyViewLut");
    sky.skyLutTexLoc = GetShaderLocation(sky.shader, "u_skyViewLut");
    sky.hasVolCloudLoc = GetShaderLocation(sky.shader, "u_hasVolCloudTex");
    sky.volCloudTexLoc = GetShaderLocation(sky.shader, "u_volCloudTex");
    sky.skyScrInvLoc = GetShaderLocation(sky.shader, "u_skyScreenInv");
    sky.hasBakedSkyLoc = GetShaderLocation(sky.shader, "u_hasBakedSky");
    sky.bakedSkyTexLoc = GetShaderLocation(sky.shader, "u_bakedSkyTex");
    sky.ready = (sky.shader.id != 0 && sky.sunLoc >= 0 && sky.skyLoc >= 0 &&
                 sky.hazeLoc >= 0 && sky.colorLoc >= 0);
    if (sky.model.materialCount > 0)
        sky.model.materials[0].shader = sky.shader;
    return sky;
}

void MapProp_PrepareSkyDome(MapSkyDome *sky)
{
    if (!sky || !sky->ready || sky->hasBakedSkyLoc < 0 || sky->bakedSkyTexLoc < 0)
        return;
#if defined(GRAPHICS_API_VULKAN) && (defined(__GNUC__) || defined(__clang__))
    EnvFrameLighting lighting = Environment_GetFrameLighting();
    const float night = fmaxf(Environment_GetNightFactor(), sky->nightFloor);
    // Procedural night sky skips the heavy cumulus FBM and renders crisp pixel-sharp stars/moon.
    if (night > 0.05f)
    {
        sky->bakedValid = false;
        return;
    }
    MapProp_EnsureSkyBakeCompute();
    if (s_skyBakeComp == 0)
        return;

    Vector3 sun = Vector3Negate(lighting.sunDirection);
    Color ambient = lighting.skyAmbient;
    Color haze = lighting.atmosphere.color;
    Color direct = lighting.sunColor;
    const float inv255 = 1.0f / 255.0f;
    const float sunScale = lighting.sunIntensity * inv255;
    const float moon = 1.0f - Clamp(sky->moonOcclusion, 0.0f, 1.0f);
    const float key[15] = {
        sun.x, sun.y, sun.z,
        (float)ambient.r * inv255, (float)ambient.g * inv255, (float)ambient.b * inv255,
        (float)haze.r * inv255, (float)haze.g * inv255, (float)haze.b * inv255,
        (float)direct.r * sunScale, (float)direct.g * sunScale, (float)direct.b * sunScale,
        night, moon, sky->cumulus
    };
    if (sky->bakedValid && sky->bakedTex.id != 0)
    {
        bool unchanged = true;
        for (int i = 0; i < 15; ++i)
        {
            if (fabsf(key[i] - sky->bakedKey[i]) > 1e-4f)
            {
                unchanged = false;
                break;
            }
        }
        if (unchanged)
            return;
    }

    const int kBakeW = 1024;
    const int kBakeH = 512;
    if (sky->bakedTex.id == 0)
    {
        unsigned int tid = rlvkLoadTexture2DMips(kBakeW, kBakeH,
                                                 RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
        if (tid == 0)
            return;
        sky->bakedTex = (Texture2D){
            .id = tid, .width = kBakeW, .height = kBakeH, .mipmaps = 1,
            .format = RL_PIXELFORMAT_UNCOMPRESSED_R16G16B16A16
        };
        SetTextureFilter(sky->bakedTex, TEXTURE_FILTER_BILINEAR);
        // Horizontal azimuth wraps seamlessly across +-pi; sky_dome.fs clamps V to [0.002, 0.998].
        SetTextureWrap(sky->bakedTex, TEXTURE_WRAP_REPEAT);
    }

    float params[4] = { night, moon, sky->cumulus, 0.0f };
    int outSize[2] = { kBakeW, kBakeH };
    rlEnableShader(s_skyBakeComp);
    if (s_skyBakeLocSun    >= 0) rlSetUniform(s_skyBakeLocSun,    &key[0],  RL_SHADER_UNIFORM_VEC3, 1);
    if (s_skyBakeLocSky    >= 0) rlSetUniform(s_skyBakeLocSky,    &key[3],  RL_SHADER_UNIFORM_VEC3, 1);
    if (s_skyBakeLocHaze   >= 0) rlSetUniform(s_skyBakeLocHaze,   &key[6],  RL_SHADER_UNIFORM_VEC3, 1);
    if (s_skyBakeLocColor  >= 0) rlSetUniform(s_skyBakeLocColor,  &key[9],  RL_SHADER_UNIFORM_VEC3, 1);
    if (s_skyBakeLocParams >= 0) rlSetUniform(s_skyBakeLocParams, params,   RL_SHADER_UNIFORM_VEC4, 1);
    if (s_skyBakeLocSize   >= 0) rlSetUniform(s_skyBakeLocSize,   outSize,  RL_SHADER_UNIFORM_IVEC2, 1);
    rlvkBindComputeStorageImage(0, sky->bakedTex.id, 0, false);
    rlComputeShaderDispatch((unsigned int)((kBakeW + 7) / 8),
                            (unsigned int)((kBakeH + 7) / 8), 1);
    rlDisableShader();
    rlvkMemoryBarrierImage(sky->bakedTex.id, true);

    memcpy(sky->bakedKey, key, sizeof(key));
    sky->bakedValid = true;
#endif
}

void MapProp_DrawSkyDome(const MapSkyDome *sky)
{
    if (!sky || !sky->ready)
        return;

    EnvFrameLighting lighting = Environment_GetFrameLighting();
    Vector3 sun = Vector3Negate(lighting.sunDirection);
    Color ambient = lighting.skyAmbient;
    Color haze = lighting.atmosphere.color;
    Color direct = lighting.sunColor;

    const float inv255 = 1.0f / 255.0f;
    const float sunScale = lighting.sunIntensity * inv255;
    float skyRGB[3] = {(float)ambient.r * inv255, (float)ambient.g * inv255, (float)ambient.b * inv255};
    float hazeRGB[3] = {(float)haze.r * inv255, (float)haze.g * inv255, (float)haze.b * inv255};
    float sunRGB[3] = {(float)direct.r * sunScale, (float)direct.g * sunScale, (float)direct.b * sunScale};

    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    BeginShaderMode(sky->shader);
    SetShaderValue(sky->shader, sky->sunLoc, &sun, SHADER_UNIFORM_VEC3);
    SetShaderValue(sky->shader, sky->skyLoc, skyRGB, SHADER_UNIFORM_VEC3);
    SetShaderValue(sky->shader, sky->hazeLoc, hazeRGB, SHADER_UNIFORM_VEC3);
    SetShaderValue(sky->shader, sky->colorLoc, sunRGB, SHADER_UNIFORM_VEC3);
    const float night = fmaxf(Environment_GetNightFactor(), sky->nightFloor);
    const float moon = 1.0f - Clamp(sky->moonOcclusion, 0.0f, 1.0f);
    if (sky->nightLoc >= 0)
        SetShaderValue(sky->shader, sky->nightLoc, &night, SHADER_UNIFORM_FLOAT);
    if (sky->moonLoc >= 0)
        SetShaderValue(sky->shader, sky->moonLoc, &moon, SHADER_UNIFORM_FLOAT);
    if (sky->cumulusLoc >= 0)
        SetShaderValue(sky->shader, sky->cumulusLoc, &sky->cumulus, SHADER_UNIFORM_FLOAT);
    {
        float hasBaked = (sky->bakedValid && sky->bakedTex.id != 0 && night <= 0.05f) ? 1.0f : 0.0f;
        AtmosphereLUT_SetActiveSkyDome(sky->bakedTex, hasBaked > 0.5f, sky->nightFloor, moon);
        if (sky->hasBakedSkyLoc >= 0) SetShaderValue(sky->shader, sky->hasBakedSkyLoc, &hasBaked, SHADER_UNIFORM_FLOAT);
        if (hasBaked > 0.5f && sky->bakedSkyTexLoc >= 0) SetShaderValueTexture(sky->shader, sky->bakedSkyTexLoc, sky->bakedTex);

        Texture2D skyLut = AtmosphereLUT_GetSkyViewLUT();
        float hasLut = (AtmosphereLUT_IsReady() && skyLut.id != 0) ? 1.0f : 0.0f;
        if (sky->hasSkyLutLoc >= 0) SetShaderValue(sky->shader, sky->hasSkyLutLoc, &hasLut, SHADER_UNIFORM_FLOAT);
        if (hasLut > 0.5f && sky->skyLutTexLoc >= 0) SetShaderValueTexture(sky->shader, sky->skyLutTexLoc, skyLut);

        Texture2D cloudTex = VolumetricClouds_GetCloudTexture();
        float hasCloud = (VolumetricClouds_IsActive() && cloudTex.id != 0) ? 1.0f : 0.0f;
        int sw = SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : GetScreenWidth();
        int sh = SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : GetScreenHeight();
        Vector2 sInv = { sw > 0 ? 1.0f / (float)sw : 0.0f, sh > 0 ? 1.0f / (float)sh : 0.0f };
        if (sky->hasVolCloudLoc >= 0) SetShaderValue(sky->shader, sky->hasVolCloudLoc, &hasCloud, SHADER_UNIFORM_FLOAT);
        if (sky->skyScrInvLoc   >= 0) SetShaderValue(sky->shader, sky->skyScrInvLoc,   &sInv,     SHADER_UNIFORM_VEC2);
        if (hasCloud > 0.5f && sky->volCloudTexLoc >= 0) SetShaderValueTexture(sky->shader, sky->volCloudTexLoc, cloudTex);
    }
    DrawModel(sky->model, camera.position, 50.0f, WHITE);
    rlDrawRenderBatchActive();
    EndShaderMode();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
}

void MapProp_UnloadSkyDome(MapSkyDome *sky)
{
    if (!sky)
        return;
    if (sky->bakedTex.id != 0)
        rlUnloadTexture(sky->bakedTex.id);
    if (sky->model.meshCount)
        UnloadModel(sky->model);
    *sky = (MapSkyDome){0};
}
