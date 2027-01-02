// Generalized World Surface Receiver, Mask Baker, and Mitered Road/River Ribbon Builders
// Included into map_props.c — not a standalone compilation unit.

#include <stdint.h>
#include <limits.h>

enum { MAP_SURFACE_MATERIAL_SLOTS = 12 };

static float MapSurface_Smooth(float edge0, float edge1, float value)
{
    const float span = edge1 - edge0;
    if (!(span > 1e-6f)) return (value >= edge0) ? 1.0f : 0.0f;
    const float t = Clamp((value - edge0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float MapSurface_PointSegmentDist(Vector2 p, Vector2 a, Vector2 b)
{
    const Vector2 seg = Vector2Subtract(b, a);
    const float lenSq = Vector2LengthSqr(seg);
    const float t = (lenSq > 1e-8f) ? Clamp(Vector2DotProduct(Vector2Subtract(p, a), seg) / lenSq, 0.0f, 1.0f) : 0.0f;
    return Vector2Distance(p, Vector2Add(a, Vector2Scale(seg, t)));
}

MapSurfaceShader MapSurface_LoadShader(const char *defines, bool batch)
{
    const Shader shader = ResourceManager_LoadShaderVariant(
        "maps/toolkit/shaders/map_surface.vs",
        "maps/toolkit/shaders/map_surface.fs", defines);
    if (!shader.id || !shader.locs || shader.id == rlGetShaderIdDefault())
        return (MapSurfaceShader){0};
    const int lightDir = GetShaderLocation(shader, "u_surfaceLightDir");
    if (lightDir < 0) return (MapSurfaceShader){0};
    const int cloud = GetShaderLocation(shader, "u_cloudNoise");
    if (!batch) {
        MapShadow_ConfigureShader(shader);
        shader.locs[SHADER_LOC_MAP_METALNESS] = cloud;
        const int soil = GetShaderLocation(shader, "u_earthGrain");
        if (soil >= 0) shader.locs[SHADER_LOC_MAP_NORMAL] = soil;
        const int regMacro = GetShaderLocation(shader, "u_regionMacroTex");
        if (regMacro >= 0) shader.locs[SHADER_LOC_MAP_ROUGHNESS] = regMacro;
        // MATERIAL_MAP_OCCLUSION (4) and MATERIAL_MAP_HEIGHT (6) are owned by
        // MapShadow_ConfigureShader (shadowMap / staticShadowMap); use EMISSION (5).
        const int surfGrain = GetShaderLocation(shader, "u_surfaceGrain");
        if (surfGrain >= 0) shader.locs[SHADER_LOC_MAP_EMISSION] = surfGrain;
    }
    return (MapSurfaceShader){
        .shader = shader,
        .lightDir = lightDir,
        .strength = GetShaderLocation(shader, "u_surfaceShadowStrength"),
        .shadowMap = GetShaderLocation(shader, "shadowMap"),
        .staticMap = GetShaderLocation(shader, "staticShadowMap"),
        .sunColor = GetShaderLocation(shader, "u_surfaceSunColor"),
        .skyAmbient = GetShaderLocation(shader, "u_surfaceSkyAmbient"),
        .groundAmbient = GetShaderLocation(shader, "u_surfaceGroundAmbient"),
        .upView = GetShaderLocation(shader, "u_surfaceUpView"),
        .cloud = cloud,
        .worldFromView = GetShaderLocation(shader, "u_worldFromView"),
        .debug = GetShaderLocation(shader, "u_surfaceDebug"),
        .gfxDebugView = GetShaderLocation(shader, "u_gfxDebugView"),
        .gfxDebugFlags = GetShaderLocation(shader, "u_gfxDebugFlags"),
        .night = GetShaderLocation(shader, "u_surfaceNight"),
        .haze = GetShaderLocation(shader, "u_surfaceHaze"),
        .aerialSkip = GetShaderLocation(shader, "u_surfaceAerialSkip"),
        .lamp = GetShaderLocation(shader, "u_lamp"),
        .regionMacroTex = GetShaderLocation(shader, "u_regionMacroTex"),
        .regionMacroBounds = GetShaderLocation(shader, "u_regionMacroBounds"),
        .hasRegionMacro = GetShaderLocation(shader, "u_hasRegionMacro"),
        .surfaceGrain = GetShaderLocation(shader, "u_surfaceGrain"),
        .hasSurfaceGrain = GetShaderLocation(shader, "u_hasSurfaceGrain"),
        .stoneWeather = GetShaderLocation(shader, "u_stoneWeather"),
        .surfaceBounds = GetShaderLocation(shader, "u_surfaceBounds"),
        .streamWave = GetShaderLocation(shader, "u_streamWave"),
        .streamRange = GetShaderLocation(shader, "u_streamRange"),
        .paddyRect = GetShaderLocation(shader, "u_paddyRect"),
        .paddyGridNS = GetShaderLocation(shader, "u_paddyGridNS"),
        .paddyGrid = GetShaderLocation(shader, "u_paddyGrid"),
        .clayGradient = GetShaderLocation(shader, "u_clayGradient"),
        .clayColorA = GetShaderLocation(shader, "u_clayColorA"),
        .clayColorB = GetShaderLocation(shader, "u_clayColorB"),
        .roadStyle = GetShaderLocation(shader, "u_roadStyle"),
        .roadDetail = GetShaderLocation(shader, "u_roadDetail"),
        .roadEdge = GetShaderLocation(shader, "u_roadEdge"),
        .roadGravelDark = GetShaderLocation(shader, "u_roadGravelDark"),
        .roadGravelLight = GetShaderLocation(shader, "u_roadGravelLight"),
        .roadVergeTint = GetShaderLocation(shader, "u_roadVergeTint"),
    };
}

void MapSurface_Begin(MapSurfaceShader receiver, const MapSurfaceLightingState *lighting,
                      int debugView, bool batch)
{
    if (receiver.shader.id == 0 || !lighting) return;
    BeginShaderMode(receiver.shader);
    MapShadow_UpdateShader(receiver.shader);
    Matrix transform = rlGetMatrixTransform();
    if (receiver.worldFromView >= 0)
        SetShaderValueMatrix(receiver.shader, receiver.worldFromView, MatrixInvert(transform));
    if (receiver.debug >= 0)
        SetShaderValue(receiver.shader, receiver.debug, &debugView, SHADER_UNIFORM_INT);
    if (receiver.gfxDebugView >= 0) {
        int dv = (int)GfxDebug_GetView();
        SetShaderValue(receiver.shader, receiver.gfxDebugView, &dv, SHADER_UNIFORM_INT);
    }
    if (receiver.gfxDebugFlags >= 0) {
        int df = (int)GfxDebug_GetShaderFlags();
        SetShaderValue(receiver.shader, receiver.gfxDebugFlags, &df, SHADER_UNIFORM_INT);
    }
    if (receiver.night >= 0)
        SetShaderValue(receiver.shader, receiver.night, &lighting->night, SHADER_UNIFORM_FLOAT);
    if (receiver.haze >= 0) {
        const Vector3 haze = {lighting->sky.r / 255.0f, lighting->sky.g / 255.0f, lighting->sky.b / 255.0f};
        SetShaderValue(receiver.shader, receiver.haze, &haze, SHADER_UNIFORM_VEC3);
    }
    if (receiver.aerialSkip >= 0) {
        const float skip = AtmosphereLUT_IsAerialPassActive() ? 1.0f : 0.0f;
        SetShaderValue(receiver.shader, receiver.aerialSkip, &skip, SHADER_UNIFORM_FLOAT);
    }
    Environment_BindCloudShadowShader(receiver.shader);
    transform.m12 = transform.m13 = transform.m14 = 0.0f;
    const Vector3 light = Vector3Normalize(Vector3Transform(Vector3Negate(lighting->sunDirection), transform));
    const float strength = lighting->direct;
    SetShaderValue(receiver.shader, receiver.lightDir, &light, SHADER_UNIFORM_VEC3);
    SetShaderValue(receiver.shader, receiver.strength, &strength, SHADER_UNIFORM_FLOAT);
    const Vector3 sunColor = {lighting->sun.r / 255.0f, lighting->sun.g / 255.0f, lighting->sun.b / 255.0f};
    const Color skyAmbient = Environment_GetSkyAmbient();
    const Color groundAmbient = Environment_GetGroundAmbient();
    const Vector3 skyColor = {skyAmbient.r / 255.0f, skyAmbient.g / 255.0f, skyAmbient.b / 255.0f};
    const Vector3 groundColor = {groundAmbient.r / 255.0f, groundAmbient.g / 255.0f, groundAmbient.b / 255.0f};
    Vector3 upView = Vector3Transform((Vector3){0.0f, 1.0f, 0.0f}, transform);
    const float upLength = Vector3Length(upView);
    if (upLength > 0.0001f) upView = Vector3Scale(upView, 1.0f / upLength);
    if (receiver.sunColor >= 0) SetShaderValue(receiver.shader, receiver.sunColor, &sunColor, SHADER_UNIFORM_VEC3);
    if (receiver.skyAmbient >= 0) SetShaderValue(receiver.shader, receiver.skyAmbient, &skyColor, SHADER_UNIFORM_VEC3);
    if (receiver.groundAmbient >= 0) SetShaderValue(receiver.shader, receiver.groundAmbient, &groundColor, SHADER_UNIFORM_VEC3);
    if (receiver.upView >= 0) SetShaderValue(receiver.shader, receiver.upView, &upView, SHADER_UNIFORM_VEC3);
    IBL_BindSHOnly(receiver.shader);
    ClusteredLights_BindUniforms(receiver.shader);
    if (batch) {
        const Texture2D dynamic = EnvShadow_GetShadowMap(), fixed = EnvShadow_GetStaticShadowMap();
        const Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        SetShaderValueTexture(receiver.shader, receiver.shadowMap, dynamic.id ? dynamic : fallback);
        SetShaderValueTexture(receiver.shader, receiver.staticMap, fixed.id ? fixed : fallback);
        const Texture2D noise = Environment_GetCloudShadowFrame().noiseTexture;
        if (receiver.cloud >= 0) SetShaderValueTexture(receiver.shader, receiver.cloud, noise.id ? noise : fallback);
    }
}

void MapSurface_SetTerrainParams(MapSurfaceShader receiver, const MapSurfaceTerrainParams *params)
{
    if (!receiver.shader.id || !params) return;
    const float spanX = fmaxf(params->maxX - params->minX, 1e-4f);
    const float spanZ = fmaxf(params->maxZ - params->minZ, 1e-4f);
    const Vector4 bounds = {params->minX, params->minZ, 1.0f / spanX, 1.0f / spanZ};
    if (receiver.surfaceBounds >= 0)
        SetShaderValue(receiver.shader, receiver.surfaceBounds, &bounds, SHADER_UNIFORM_VEC4);
    if (receiver.streamWave >= 0)
        SetShaderValue(receiver.shader, receiver.streamWave, &params->streamWave, SHADER_UNIFORM_VEC4);
    if (receiver.streamRange >= 0)
        SetShaderValue(receiver.shader, receiver.streamRange, &params->streamRange, SHADER_UNIFORM_VEC4);
    if (receiver.paddyRect >= 0)
        SetShaderValue(receiver.shader, receiver.paddyRect, &params->paddyRect, SHADER_UNIFORM_VEC4);
    if (receiver.paddyGrid >= 0)
        SetShaderValue(receiver.shader, receiver.paddyGrid, &params->paddyGrid, SHADER_UNIFORM_VEC4);
    if (receiver.paddyGridNS >= 0)
        SetShaderValue(receiver.shader, receiver.paddyGridNS, &params->paddyGridNS, SHADER_UNIFORM_VEC4);
    if (receiver.clayGradient >= 0)
        SetShaderValue(receiver.shader, receiver.clayGradient, &params->clayGradient, SHADER_UNIFORM_VEC4);
    if (receiver.clayColorA >= 0)
        SetShaderValue(receiver.shader, receiver.clayColorA, &params->clayColorA, SHADER_UNIFORM_VEC3);
    if (receiver.clayColorB >= 0)
        SetShaderValue(receiver.shader, receiver.clayColorB, &params->clayColorB, SHADER_UNIFORM_VEC3);
}

void MapSurface_SetRoadParams(MapSurfaceShader receiver, const MapSurfaceRoadParams *params)
{
    if (!receiver.shader.id || !params) return;
    if (receiver.roadStyle >= 0)
        SetShaderValue(receiver.shader, receiver.roadStyle, &params->style, SHADER_UNIFORM_VEC4);
    if (receiver.roadDetail >= 0)
        SetShaderValue(receiver.shader, receiver.roadDetail, &params->detail, SHADER_UNIFORM_VEC4);
    if (receiver.roadEdge >= 0)
        SetShaderValue(receiver.shader, receiver.roadEdge, &params->edge, SHADER_UNIFORM_VEC4);
    if (receiver.roadGravelDark >= 0)
        SetShaderValue(receiver.shader, receiver.roadGravelDark, &params->gravelDark, SHADER_UNIFORM_VEC3);
    if (receiver.roadGravelLight >= 0)
        SetShaderValue(receiver.shader, receiver.roadGravelLight, &params->gravelLight, SHADER_UNIFORM_VEC3);
    if (receiver.roadVergeTint >= 0)
        SetShaderValue(receiver.shader, receiver.roadVergeTint, &params->vergeTint, SHADER_UNIFORM_VEC3);
}

MapSurfaceRoadParams MapProp_DefaultDirtRoadParams(void)
{
    return (MapSurfaceRoadParams){
        .style = {0.86f, 1.00f, 0.58f, 0.22f},
        .detail = {1.00f, 0.032f, 0.42f, 1.00f},
        .edge = {0.55f, 0.64f, 0.68f, 0.94f},
        .gravelDark = {0.41f, 0.34f, 0.27f},
        .gravelLight = {0.68f, 0.59f, 0.47f},
        .vergeTint = {0.34f, 0.345f, 0.17f},
    };
}

MapSurfaceRoadParams MapProp_DefaultDryStreamRoadParams(void)
{
    return (MapSurfaceRoadParams){
        .style = {1.00f, 0.00f, 1.00f, 0.21f},
        .detail = {1.00f, 0.00f, 1.00f, 1.00f},
        .edge = {0.00f, 0.38f, 0.00f, 0.00f},
        .gravelDark = {0.43f, 0.37f, 0.31f},
        .gravelLight = {0.69f, 0.61f, 0.50f},
        .vergeTint = {0.34f, 0.345f, 0.17f},
    };
}

MapSurfaceRoadParams MapProp_DefaultLateriteRoadParams(void)
{
    return (MapSurfaceRoadParams){
        .style = {0.78f, 0.92f, 0.56f, 0.18f},
        .detail = {0.95f, 0.028f, 0.36f, 1.00f},
        .edge = {0.48f, 0.62f, 0.62f, 0.92f},
        .gravelDark = {0.45f, 0.27f, 0.20f},
        .gravelLight = {0.72f, 0.48f, 0.36f},
        .vergeTint = {0.40f, 0.36f, 0.19f},
    };
}

MapSurfaceRoadParams MapProp_DefaultRammedEarthRoadParams(void)
{
    return (MapSurfaceRoadParams){
        .style = {0.72f, 0.90f, 0.52f, 0.26f},
        .detail = {0.95f, 0.030f, 0.42f, 1.00f},
        .edge = {0.50f, 0.62f, 0.64f, 0.92f},
        .gravelDark = {0.42f, 0.40f, 0.35f},
        .gravelLight = {0.68f, 0.65f, 0.56f},
        .vergeTint = {0.31f, 0.35f, 0.18f},
    };
}

MapSurfaceRoadParams MapProp_DefaultStoneRoadParams(void)
{
    return (MapSurfaceRoadParams){
        .style = {0.84f, 0.94f, 0.60f, 0.30f},
        .detail = {0.85f, 0.018f, 0.46f, 0.95f},
        .edge = {0.28f, 0.58f, 0.56f, 0.90f},
        .gravelDark = {0.38f, 0.40f, 0.38f},
        .gravelLight = {0.66f, 0.66f, 0.60f},
        .vergeTint = {0.30f, 0.34f, 0.18f},
    };
}

MapSurfaceRoadParams MapProp_DefaultDikeRoadParams(void)
{
    return (MapSurfaceRoadParams){
        .style = {0.38f, 0.00f, 0.28f, 0.38f},
        .detail = {0.85f, 0.00f, 0.40f, 0.85f},
        .edge = {0.00f, 0.00f, 0.00f, 0.00f},
        .gravelDark = {0.42f, 0.37f, 0.29f},
        .gravelLight = {0.64f, 0.57f, 0.45f},
        .vergeTint = {0.28f, 0.34f, 0.16f},
    };
}

void MapSurface_SetLamp(MapSurfaceShader receiver, Vector4 lamp)
{
    if (receiver.shader.id && receiver.lamp >= 0)
        SetShaderValue(receiver.shader, receiver.lamp, &lamp, SHADER_UNIFORM_VEC4);
}

void MapSurface_SetStoneWeather(MapSurfaceShader receiver, float strength)
{
    if (receiver.shader.id && receiver.stoneWeather >= 0)
        SetShaderValue(receiver.shader, receiver.stoneWeather, &strength, SHADER_UNIFORM_FLOAT);
}

void MapSurface_SetSurfaceGrain(MapSurfaceShader receiver, bool enabled)
{
    if (receiver.shader.id && receiver.hasSurfaceGrain >= 0) {
        const float val = enabled ? 1.0f : 0.0f;
        SetShaderValue(receiver.shader, receiver.hasSurfaceGrain, &val, SHADER_UNIFORM_FLOAT);
    }
}

static void MapSurface_BindMaterialMaps(Material *material)
{
    const Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    MapShadow_AttachMaterial(material);
    const Texture2D noise = Environment_GetCloudShadowFrame().noiseTexture;
    material->maps[MATERIAL_MAP_METALNESS].texture = noise.id ? noise : fallback;
    if (material->maps[MATERIAL_MAP_EMISSION].texture.id == 0)
        material->maps[MATERIAL_MAP_EMISSION].texture = fallback;
}

void MapSurface_DrawModel(Model model, Color tint, Shader shader, Texture2D diffuseOverride)
{
    if (!shader.id) {
        DrawModel(model, (Vector3){0}, 1.0f, tint);
        return;
    }
    for (int i = 0; i < model.meshCount; ++i) {
        if (!model.materials || !model.meshMaterial || !model.meshes) return;
        const int slot = model.meshMaterial[i];
        if (slot < 0 || slot >= model.materialCount || !model.materials[slot].maps) continue;
        Material material = model.materials[slot];
        MaterialMap maps[MAP_SURFACE_MATERIAL_SLOTS];
        memcpy(maps, material.maps, sizeof(maps));
        material.maps = maps;
        material.shader = shader;
        maps[MATERIAL_MAP_DIFFUSE].color = tint;
        if (diffuseOverride.id)
            maps[MATERIAL_MAP_DIFFUSE].texture = diffuseOverride;
        MapSurface_BindMaterialMaps(&material);
        DrawMesh(model.meshes[i], material, model.transform);
    }
}

void MapSurface_DrawModelEx(Model model, Matrix worldTransform, Color tint, Shader shader, Shader depthCaster)
{
    const Matrix transform = MatrixMultiply(model.transform, worldTransform);
    if (depthCaster.id) {
        // Depth-only shadow pass: reuse one textureless material so Vulkan skips per-submesh
        // diffuse/normal/shadow/cloud descriptor binds on multi-mesh architectural models.
        MaterialMap depthMaps[MAP_SURFACE_MATERIAL_SLOTS] = {0};
        Material depthMat = {.shader = depthCaster, .maps = depthMaps};
        for (int i = 0; i < model.meshCount; ++i)
            DrawMesh(model.meshes[i], depthMat, transform);
        return;
    }
    for (int i = 0; i < model.meshCount; ++i) {
        if (!model.materials || !model.meshMaterial || !model.meshes) return;
        const int slot = model.meshMaterial[i];
        if (slot < 0 || slot >= model.materialCount || !model.materials[slot].maps) continue;
        Material material = model.materials[slot];
        MaterialMap maps[MAP_SURFACE_MATERIAL_SLOTS];
        memcpy(maps, material.maps, sizeof(maps));
        material.maps = maps;
        material.shader = shader;
        maps[MATERIAL_MAP_DIFFUSE].color = ColorTint(maps[MATERIAL_MAP_DIFFUSE].color, tint);
        MapSurface_BindMaterialMaps(&material);
        DrawMesh(model.meshes[i], material, transform);
    }
}

static inline int MapSurface_MaskIndex(float value, int limit)
{
    if (!(value > 0.0f)) return 0;
    return (double)value >= limit ? limit : (int)value;
}

Texture2D MapProp_BakeTerrainMaskTexture(const MapTerrainMaskBakeConfig *cfg)
{
    if (!cfg || cfg->width < 16 || cfg->height < 16 ||
        !(cfg->maxX > cfg->minX) || !(cfg->maxZ > cfg->minZ) ||
        (cfg->pathCount > 0 && !cfg->paths) ||
        (uint64_t)cfg->width * cfg->height > INT_MAX / sizeof(Color))
        return (Texture2D){0};

    const int W = cfg->width;
    const int H = cfg->height;
    const float dx = (cfg->maxX - cfg->minX) / (float)W;
    const float dz = (cfg->maxZ - cfg->minZ) / (float)H;

    if (!isfinite(dx) || !isfinite(dz) || dx <= 0 || dz <= 0)
        return (Texture2D){0};

    Image field = {0};
    if (cfg->grainImagePath && cfg->grainImagePath[0]) {
        field = LoadImage(cfg->grainImagePath);
        if (field.data) {
            ImageResize(&field, W, H);
            ImageFormat(&field, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        }
    }
    if (!field.data || field.width != W || field.height != H ||
        field.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        if (field.data) UnloadImage(field);
        field = GenImageColor(W, H, BLACK);
    }
    Color *pixels = (Color *)field.data;
    if (!pixels) return (Texture2D){0};

    double sum = 0.0;
    for (int i = 0; i < W * H; ++i) sum += pixels[i].g;
    const float mean = (float)(sum / (double)(W * H));

    const float spanX = fmaxf(cfg->yardOuterRx - cfg->yardInnerRx, 0.5f);
    const float spanZ = fmaxf(cfg->yardOuterRz - cfg->yardInnerRz, 0.5f);
    const float warpScale = fmaxf(fminf(spanX, spanZ), 2.5f);
    const float yardLimit = 1.05f + 2.6f / warpScale;
    for (int r = 0; r < H; ++r) {
        const float z = cfg->minZ + ((float)r + 0.5f) * dz;
        for (int c = 0; c < W; ++c) {
            const int i = r * W + c;
            const float x = cfg->minX + ((float)c + 0.5f) * dx;
            const float grain = Clamp(195.0f + 1.75f * ((float)pixels[i].g - mean), 98.0f, 255.0f);
            unsigned char yardR = 0;
            if (cfg->yardIntensity > 0.0f) {
                const float ox = fmaxf(fabsf(x - cfg->yardCenter.x) - cfg->yardInnerRx, 0.0f);
                const float oz = fmaxf(fabsf(z - cfg->yardCenter.y) - cfg->yardInnerRz, 0.0f);
                // EdgeNoise is clamped to [-1,1]. Outside this box the mask is zero.
                if (ox <= spanX * yardLimit && oz <= spanZ * yardLimit) {
                    const float d = hypotf(ox / spanX, oz / spanZ);
                    if (d <= yardLimit) {
                        const float warp = 2.6f * MapFlora_EdgeNoise(x, z);
                        const float yardMask = 1.0f - MapSurface_Smooth(0.0f, 1.05f, d + warp / warpScale);
                        yardR = (unsigned char)fminf(255.0f, cfg->yardIntensity * yardMask);
                    }
                }
            }
            pixels[i] = (Color){yardR, 0, 0, (unsigned char)grain};
        }
    }

    for (int k = 0; k < cfg->pathCount; ++k) {
        const MapSurfacePathSegment path = cfg->paths[k];
        if (!isfinite(path.halfWidth) || path.halfWidth < 0.0f ||
            !isfinite(path.a.x) || !isfinite(path.a.y) ||
            !isfinite(path.b.x) || !isfinite(path.b.y)) continue;
        const float margin = path.halfWidth + 2.0f;
        const int x0 = MapSurface_MaskIndex((fminf(path.a.x, path.b.x) - margin - cfg->minX) / dx, W);
        const int x1 = MapSurface_MaskIndex((fmaxf(path.a.x, path.b.x) + margin - cfg->minX) / dx + 1.0f, W);
        const int z0 = MapSurface_MaskIndex((fminf(path.a.y, path.b.y) - margin - cfg->minZ) / dz, H);
        const int z1 = MapSurface_MaskIndex((fmaxf(path.a.y, path.b.y) + margin - cfg->minZ) / dz + 1.0f, H);
        for (int r = z0; r < z1; ++r) {
            for (int c = x0; c < x1; ++c) {
                const Vector2 at = {cfg->minX + ((float)c + 0.5f) * dx, cfg->minZ + ((float)r + 0.5f) * dz};
                const float d = MapSurface_PointSegmentDist(at, path.a, path.b);
                // Includes maximum noise displacement and the wheel-track falloff.
                if (!isfinite(d) || d > margin) continue;
                const float widthWarp = 0.48f * MapFlora_EdgeNoise(at.x * 1.15f, at.y * 1.15f);
                const float road = 1.0f - MapSurface_Smooth(path.halfWidth - 0.85f, path.halfWidth + 1.35f, d + widthWarp);
                const float rut = 1.0f - MapSurface_Smooth(0.13f, 0.55f, fabsf(d - 0.30f * path.halfWidth));
                Color *pixel = &pixels[r * W + c];
                pixel->r = (unsigned char)fmaxf((float)pixel->r, 255.0f * road);
                if (path.halfWidth >= 2.1f)
                    pixel->g = (unsigned char)fmaxf((float)pixel->g, 255.0f * rut);
            }
        }
    }

    if (cfg->meadowPlacements && cfg->meadowCount > 0) {
        MapProp_BakeMeadowCoverage(pixels, W, H,
            (Vector4){cfg->minX, cfg->minZ, cfg->maxX - cfg->minX, cfg->maxZ - cfg->minZ},
            cfg->meadowPlacements, cfg->meadowCount);
    }

    Texture2D texture = LoadTextureFromImage(field);
    UnloadImage(field);
    if (texture.id) {
        GenTextureMipmaps(&texture);
        SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(texture, TEXTURE_WRAP_REPEAT);
    }
    return texture;
}

static inline uint32_t MapSurface_WrapMod(int v, int period)
{
    int m = v % period;
    return (uint32_t)(m < 0 ? m + period : m);
}

static inline float MapSurface_HashPeriodic(int ix, int iy, int period, uint32_t seed)
{
    uint32_t x = MapSurface_WrapMod(ix, period);
    uint32_t y = MapSurface_WrapMod(iy, period);
    uint32_t h = (x * 374761393u) ^ (y * 668265263u) ^ (seed * 2246822519u);
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    return (float)(h & 0x00ffffffu) * (1.0f / 16777216.0f);
}

static float MapSurface_VNoisePeriodic(float x, float y, int period, uint32_t seed)
{
    const float fx = floorf(x);
    const float fy = floorf(y);
    const int ix = (int)fx;
    const int iy = (int)fy;
    const float tx = x - fx;
    const float ty = y - fy;
    const float ux = tx * tx * tx * (tx * (tx * 6.0f - 15.0f) + 10.0f);
    const float uy = ty * ty * ty * (ty * (ty * 6.0f - 15.0f) + 10.0f);
    const float h00 = MapSurface_HashPeriodic(ix,     iy,     period, seed);
    const float h10 = MapSurface_HashPeriodic(ix + 1, iy,     period, seed);
    const float h01 = MapSurface_HashPeriodic(ix,     iy + 1, period, seed);
    const float h11 = MapSurface_HashPeriodic(ix + 1, iy + 1, period, seed);
    const float a = h00 + (h10 - h00) * ux;
    const float b = h01 + (h11 - h01) * ux;
    return a + (b - a) * uy;
}

Texture2D MapProp_LoadTerrainGrainTexture(const char *grainImagePath)
{
    if (!grainImagePath || !grainImagePath[0]) return (Texture2D){0};
    Image src = LoadImage(grainImagePath);
    if (!src.data || src.width < 8 || src.height < 8) {
        if (src.data) UnloadImage(src);
        return (Texture2D){0};
    }
    ImageFormat(&src, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const int W = src.width, H = src.height;
    Color *pixels = (Color *)src.data;
    if (!pixels) {
        UnloadImage(src);
        return (Texture2D){0};
    }
    double sum = 0.0;
    for (int i = 0; i < W * H; ++i) sum += pixels[i].g;
    const float mean = (float)(sum / (double)(W * H));
    const float invW = 1.0f / (float)W;
    const float invH = 1.0f / (float)H;
    // Pack seamless periodic noise LUTs into the unused .rgb channels while keeping
    // .a bit-identical to the legacy grain ramp:
    //   .r = periodic vnoise (period 14) aligned to p/vec2(4.8,3.6) => ~3.33/m speckle (shared with .a!)
    //   .g = periodic 2-oct FBM (oct0 period 16 + 45-deg oct1 period 22) aligned to 120m => ~0.133/m cover
    //   .b = periodic domain-warped TerrainSediment bed.x (broad 58, bed 174) aligned to 120m => ~0.483/m
    //   .a = grass_ground_diffuse grain ramp
    for (int r = 0; r < H; ++r) {
        const float v = ((float)r + 0.5f) * invH;
        for (int c = 0; c < W; ++c) {
            const int i = r * W + c;
            const float u = ((float)c + 0.5f) * invW;
            const float vn = MapSurface_VNoisePeriodic(u * 14.0f, v * 14.0f, 14, 0x1337u);

            const float fbm = 0.500f * MapSurface_VNoisePeriodic(u * 16.0f, v * 16.0f, 16, 0x4242u)
                            + 0.250f * MapSurface_VNoisePeriodic((u + v) * 22.0f, (v - u) * 22.0f, 22, 0x9E37u)
                            + 0.0625f;

            const float broad = MapSurface_VNoisePeriodic(u * 58.0f, v * 58.0f, 58, 0x7F4Au);
            const float bed = MapSurface_VNoisePeriodic(u * 174.0f + broad * 1.65f,
                                                        v * 174.0f - broad * 1.65f, 174, 0x517Cu);
            const float sedX = broad * 0.52f + bed * 0.48f;

            const unsigned char rCh = (unsigned char)Clamp(vn * 255.0f + 0.5f, 0.0f, 255.0f);
            const unsigned char gCh = (unsigned char)Clamp(fbm * 255.0f + 0.5f, 0.0f, 255.0f);
            const unsigned char bCh = (unsigned char)Clamp(sedX * 255.0f + 0.5f, 0.0f, 255.0f);
            const unsigned char aCh = (unsigned char)Clamp(195.0f + 1.75f * ((float)pixels[i].g - mean), 98.0f, 255.0f);
            pixels[i] = (Color){rCh, gCh, bCh, aCh};
        }
    }
    Texture2D texture = LoadTextureFromImage(src);
    UnloadImage(src);
    if (texture.id) {
        GenTextureMipmaps(&texture);
        SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(texture, TEXTURE_WRAP_REPEAT);
    }
    return texture;
}

Texture2D MapProp_LoadTerrainEarthGravelTexture(const char *earthImagePath)
{
    if (!earthImagePath || !earthImagePath[0]) return (Texture2D){0};
    Image src = LoadImage(earthImagePath);
    if (!src.data || src.width < 8 || src.height < 8) {
        if (src.data) UnloadImage(src);
        return (Texture2D){0};
    }
    ImageFormat(&src, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const int W = src.width, H = src.height;
    Color *pixels = (Color *)src.data;
    if (!pixels) {
        UnloadImage(src);
        return (Texture2D){0};
    }
    // Precompute mip-4 (16x16 block) luminance grid so TerrainGrain contrast
    // c = clamp(luma / max(baseLuma, 0.09) - 1.0, -0.52, 0.58) is baked directly into .r,
    // cutting TerrainGrainPacked from 4 fetches + 2 divs to 1-2 textureGrad fetches.
    const int lw = (W >= 16) ? (W / 16) : 1;
    const int lh = (H >= 16) ? (H / 16) : 1;
    float *lowLuma = (float *)MemAlloc((unsigned int)(lw * lh) * sizeof(float));
    if (!lowLuma) {
        UnloadImage(src);
        return (Texture2D){0};
    }
    for (int by = 0; by < lh; ++by) {
        const int y0 = (by * H) / lh;
        const int y1 = ((by + 1) * H) / lh;
        for (int bx = 0; bx < lw; ++bx) {
            const int x0 = (bx * W) / lw;
            const int x1 = ((bx + 1) * W) / lw;
            double acc = 0.0;
            int cnt = 0;
            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    const Color c0 = pixels[y * W + x];
                    acc += (0.2126 * (double)c0.r + 0.7152 * (double)c0.g + 0.0722 * (double)c0.b) * (1.0 / 255.0);
                    cnt++;
                }
            }
            lowLuma[by * lw + bx] = (cnt > 0) ? (float)(acc / (double)cnt) : 0.5f;
        }
    }

    enum { GRAVEL_PERIOD = 32 };
    const float invW = 1.0f / (float)W;
    const float invH = 1.0f / (float)H;
    // Pack into 512x512 RGBA8:
    //   .r = pre-baked earth local contrast (0.0 at exact byte 120, scale 0.0045)
    //   .g = periodic 32-cell TerrainGravel mineral contrast (0.0 at exact byte 96, scale 0.0036)
    //   .b = periodic 32-cell TerrainGravel dome height ([0, 0.023m])
    //   .a = periodic 16-cell clods vnoise aligned to p/2.4 => ~6.67/m (shared with .r!)
    for (int r = 0; r < H; ++r) {
        const float v = ((float)r + 0.5f) * invH;
        const float ly = v * (float)lh - 0.5f;
        const int ly0 = (int)floorf(ly);
        const float fy = ly - (float)ly0;
        const int wy0 = (int)MapSurface_WrapMod(ly0, lh);
        const int wy1 = (int)MapSurface_WrapMod(ly0 + 1, lh);

        const float qy = v * (float)GRAVEL_PERIOD;
        const float by = floorf(qy);
        const int startY = (int)by - ((qy - by) < 0.5f ? 1 : 0);
        for (int c = 0; c < W; ++c) {
            const int i = r * W + c;
            const float u = ((float)c + 0.5f) * invW;
            const Color srcC = pixels[i];
            const float luma = (0.2126f * (float)srcC.r + 0.7152f * (float)srcC.g + 0.0722f * (float)srcC.b) * (1.0f / 255.0f);

            const float lx = u * (float)lw - 0.5f;
            const int lx0 = (int)floorf(lx);
            const float fx = lx - (float)lx0;
            const int wx0 = (int)MapSurface_WrapMod(lx0, lw);
            const int wx1 = (int)MapSurface_WrapMod(lx0 + 1, lw);
            const float b00 = lowLuma[wy0 * lw + wx0];
            const float b10 = lowLuma[wy0 * lw + wx1];
            const float b01 = lowLuma[wy1 * lw + wx0];
            const float b11 = lowLuma[wy1 * lw + wx1];
            const float baseLuma = (b00 + (b10 - b00) * fx) * (1.0f - fy) + (b01 + (b11 - b01) * fx) * fy;
            const float contrast = Clamp(luma / fmaxf(baseLuma, 0.09f) - 1.0f, -0.52f, 0.58f);

            const float qx = u * (float)GRAVEL_PERIOD;
            const float bx = floorf(qx);
            const int startX = (int)bx - ((qx - bx) < 0.5f ? 1 : 0);

            float rockX = 0.0f;
            float rockY = 0.0f;
            for (int ox = 0; ox <= 1; ++ox) {
                for (int oy = 0; oy <= 1; ++oy) {
                    const int idx = startX + ox;
                    const int idy = startY + oy;
                    const float size = MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x101u);
                    const float peak = 0.005f + 0.018f * size;
                    if (peak <= rockY) continue;
                    const float cx = (float)idx + 0.16f + 0.68f * MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x203u);
                    const float cy = (float)idy + 0.16f + 0.68f * MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x307u);
                    const float radius = 0.10f + 0.42f * size * size;
                    const float dx = qx - cx;
                    const float dy = qy - cy;
                    if (dx * dx + dy * dy > radius * radius + 1e-5f) continue;
                    const float rawAx = MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x409u) - 0.5f + 0.001f;
                    const float rawAy = MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x50Bu) - 0.5f;
                    const float axisSq = rawAx * rawAx + rawAy * rawAy;
                    const float invAx = axisSq > 1e-12f ? (1.0f / sqrtf(axisSq)) : 1.0f;
                    const float ax = axisSq > 1e-12f ? (rawAx * invAx) : 1.0f;
                    const float ay = axisSq > 1e-12f ? (rawAy * invAx) : 0.0f;
                    float lxR = dx * ax + dy * ay;
                    float lyR = -dx * ay + dy * ax;
                    lyR *= 1.0f + 0.85f * MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x60Du);
                    lxR /= radius;
                    lyR /= radius;
                    const float r2 = lxR * lxR + lyR * lyR;
                    const float dome = (1.0f - r2 > 0.0f) ? ((1.0f - r2) * peak) : 0.0f;
                    if (dome > rockY) {
                        const float mineral = -0.34f + 0.90f * MapSurface_HashPeriodic(idx, idy, GRAVEL_PERIOD, 0x70Fu);
                        rockX = mineral * (1.0f - MapSurface_Smooth(0.52f, 1.0f, r2));
                        rockY = dome;
                    }
                }
            }
            const float clods = MapSurface_VNoisePeriodic(u * 16.0f, v * 16.0f, 16, 0x8811u);
            const unsigned char rCh = (unsigned char)Clamp(120.0f + contrast / 0.0045f + 0.5f, 0.0f, 255.0f);
            const unsigned char gCh = (unsigned char)Clamp(96.0f + rockX / 0.0036f + 0.5f, 0.0f, 255.0f);
            const unsigned char bCh = (unsigned char)Clamp((rockY / 0.023f) * 255.0f + 0.5f, 0.0f, 255.0f);
            const unsigned char aCh = (unsigned char)Clamp(clods * 255.0f + 0.5f, 0.0f, 255.0f);
            pixels[i] = (Color){rCh, gCh, bCh, aCh};
        }
    }
    MemFree(lowLuma);
    Texture2D texture = LoadTextureFromImage(src);
    UnloadImage(src);
    if (texture.id) {
        GenTextureMipmaps(&texture);
        SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(texture, TEXTURE_WRAP_REPEAT);
    }
    return texture;
}

static Vector2 MapSurface_PathNormal(const MapSurfacePathSegment *path)
{
    const Vector2 d = Vector2Subtract(path->b, path->a);
    return Vector2Normalize((Vector2){d.y, -d.x});
}

static Vector2 MapSurface_PathJoin(const MapSurfacePathSegment *paths, int left, int right)
{
    const Vector2 a = MapSurface_PathNormal(&paths[left]);
    const Vector2 b = MapSurface_PathNormal(&paths[right]);
    const Vector2 join = Vector2Normalize(Vector2Add(a, b));
    const float width = (paths[left].halfWidth + paths[right].halfWidth) * 0.5f;
    return Vector2Scale(join, width / fmaxf(0.76f, Vector2DotProduct(join, b)));
}

static bool MapSurface_ContinuesPath(const MapSurfacePathSegment *paths, int leg)
{
    return leg > 0 && Vector2Distance(paths[leg - 1].b, paths[leg].a) < 0.001f;
}

Model MapProp_CreateRoadRibbon(const MapSurfacePathSegment *paths, int pathCount,
                               float (*sampleHeight)(float x, float z, void *ctx), void *ctx,
                               float stepMeters, float liftY, Color colorA, Color colorB,
                               float edgeFadeMeters, Texture2D diffuseTex)
{
    if (!paths || pathCount <= 0 || !sampleHeight) return (Model){0};
    enum { BANDS = 9 };
    static const float offsets[BANDS] = {-1.34f, -0.98f, -0.72f, -0.32f, 0.0f, 0.32f, 0.72f, 0.98f, 1.34f};
    static const unsigned char opacity[BANDS] = {0, 148, 230, 250, 238, 250, 230, 148, 0};
    const float step = (stepMeters > 0.25f) ? stepMeters : 2.45f;

    if (pathCount >= UINT16_MAX / BANDS || !isfinite(step) || !isfinite(liftY))
        return (Model){0};
    int *steps = (int *)MemAlloc((unsigned int)pathCount * sizeof(int));
    if (!steps) return (Model){0};
    int rows = 0, spans = 0;
    for (int i = 0; i < pathCount; ++i) {
        const float required = ceilf(Vector2Distance(paths[i].a, paths[i].b) / step);
        const int startRow = !MapSurface_ContinuesPath(paths, i);
        if (!isfinite(required) || !isfinite(paths[i].halfWidth) ||
            fmaxf(1.0f, required) > UINT16_MAX / BANDS - rows - startRow) {
            MemFree(steps);
            return (Model){0};
        }
        steps[i] = (int)fmaxf(1.0f, required);
        spans += steps[i];
        rows += steps[i] + startRow;
    }

    Mesh mesh = {0};
    mesh.vertexCount = rows * BANDS;
    mesh.triangleCount = spans * (BANDS - 1) * 2;
    if (mesh.vertexCount > UINT16_MAX) {
        MemFree(steps);
        return (Model){0};
    }
    mesh.vertices = (float *)MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = (float *)MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = (unsigned char *)MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = (unsigned short *)MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(steps);
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }

    unsigned short *index = mesh.indices;
    int row = 0;
    float distance = 0.0f;
    for (int leg = 0; leg < pathCount; ++leg) {
        const MapSurfacePathSegment *path = &paths[leg];
        const float length = Vector2Distance(path->a, path->b);
        const Vector2 mid = Vector2Scale(MapSurface_PathNormal(path), path->halfWidth);
        const bool joined = MapSurface_ContinuesPath(paths, leg);
        const Vector2 from = joined ? MapSurface_PathJoin(paths, leg - 1, leg) : mid;
        const Vector2 to = leg + 1 < pathCount && MapSurface_ContinuesPath(paths, leg + 1) ? MapSurface_PathJoin(paths, leg, leg + 1) : mid;
        for (int j = (joined ? 1 : 0); j <= steps[leg]; ++j, ++row) {
            const float t = (float)j / (float)steps[leg];
            const Vector2 at = Vector2Lerp(path->a, path->b, t);
            const Vector2 lateral = t < 0.5f ? Vector2Lerp(from, mid, MapSurface_Smooth(0.0f, 0.20f, t))
                                             : Vector2Lerp(mid, to, MapSurface_Smooth(0.80f, 1.0f, t));
            const float along = distance + length * t;
            const float edgeWander = 0.090f * sinf(along * 0.37f) + 0.055f * sinf(along * 0.91f) + 0.030f * sinf(along * 2.13f);
            const float fade = (edgeFadeMeters > 0.0f) ? MapSurface_Smooth(0.0f, edgeFadeMeters, along) : 1.0f;
            for (int band = 0; band < BANDS; ++band) {
                const float u = offsets[band];
                const float wanderScale = fabsf(u) > 0.50f ? 1.0f : 0.30f;
                const Vector2 q = Vector2Add(at, Vector2Scale(lateral, u * (1.0f + edgeWander * wanderScale)));
                const float gy = sampleHeight(q.x, q.y, ctx);
                const int i = row * BANDS + band;
                mesh.vertices[i * 3 + 0] = q.x;
                mesh.vertices[i * 3 + 1] = gy + liftY;
                mesh.vertices[i * 3 + 2] = q.y;
                mesh.texcoords[i * 2 + 0] = u * 1.62f;
                mesh.texcoords[i * 2 + 1] = along / 3.8f;
                const bool wheelTrack = (band == 3 || band == 5);
                const float lighter = 0.5f + 0.5f * sinf(along * 0.16f + u);
                const Color clay = ColorLerp(colorA, colorB, lighter);
                const Color stain = ColorBrightness(clay, wheelTrack ? -0.12f : 0.0f);
                mesh.colors[i * 4 + 0] = stain.r;
                mesh.colors[i * 4 + 1] = stain.g;
                mesh.colors[i * 4 + 2] = stain.b;
                mesh.colors[i * 4 + 3] = (unsigned char)((float)opacity[band] * fade);
            }
            // A new run has its own start row. Never span a bridge or a ford with road triangles.
            if (j == 0) continue;
            for (int col = 0; col < BANDS - 1; ++col) {
                const unsigned short a = (unsigned short)((row - 1) * BANDS + col);
                const unsigned short b = (unsigned short)(a + 1);
                const unsigned short c = (unsigned short)(a + BANDS);
                const unsigned short d = (unsigned short)(c + 1);
                *index++ = a; *index++ = c; *index++ = b;
                *index++ = b; *index++ = c; *index++ = d;
            }
        }
        distance += length;
    }
    MemFree(steps);
    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    if (model.materialCount > 0 && diffuseTex.id)
        SetMaterialTexture(&model.materials[0], MATERIAL_MAP_DIFFUSE, diffuseTex);
    return model;
}

static Vector2 MapSurface_SplineNormal(const Vector2 *pts, int segment)
{
    const Vector2 delta = Vector2Subtract(pts[segment + 1], pts[segment]);
    const Vector2 dir = Vector2Normalize(delta);
    return (Vector2){-dir.y, dir.x};
}

static Vector2 MapSurface_EvalCatmullRom2D(Vector2 p0, Vector2 p1, Vector2 p2, Vector2 p3, float t)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return (Vector2){
        0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t +
                (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 +
                (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3),
        0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t +
                (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 +
                (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3),
    };
}

Model MapProp_CreateRiverRibbon(const Vector2 *points, int pointCount, float halfWidth, float surfaceY,
                                int crossCols, Color shallowColor, Color deepColor, float maxDepth,
                                float (*sampleHeight)(float x, float z, void *ctx), void *ctx)
{
    if (!points || pointCount < 2 || halfWidth <= 0.0f || !sampleHeight) return (Model){0};
    const int cols = (crossCols >= 2 && crossCols <= 32) ? crossCols : 9;
    if (pointCount > UINT16_MAX / cols || !isfinite(halfWidth) || !isfinite(surfaceY))
        return (Model){0};
    const float depthSpan = fmaxf(maxDepth, 0.25f);

    // Smooth Catmull-Rom subdivision eliminates straight-segment miter kinks on regional rivers
    // and provides dense per-vertex shoreline bathymetry sampling across every bend.
    int subdiv = (pointCount >= 3) ? 5 : 1;
    while (subdiv > 1 && ((pointCount - 1) * subdiv + 1) * cols > UINT16_MAX) subdiv--;
    const int smoothCount = (pointCount - 1) * subdiv + 1;
    Vector2 *smoothPts = (Vector2 *)MemAlloc((unsigned int)smoothCount * sizeof(Vector2));
    if (!smoothPts) return (Model){0};
    if (subdiv <= 1) {
        memcpy(smoothPts, points, (size_t)pointCount * sizeof(Vector2));
    } else {
        int outIdx = 0;
        for (int i = 0; i < pointCount - 1; ++i) {
            const Vector2 p0 = points[i > 0 ? i - 1 : 0];
            const Vector2 p1 = points[i];
            const Vector2 p2 = points[i + 1];
            const Vector2 p3 = points[i + 2 < pointCount ? i + 2 : pointCount - 1];
            for (int s = 0; s < subdiv; ++s) {
                smoothPts[outIdx++] = MapSurface_EvalCatmullRom2D(p0, p1, p2, p3, (float)s / (float)subdiv);
            }
        }
        smoothPts[outIdx++] = points[pointCount - 1];
    }

    Mesh mesh = {0};
    mesh.vertexCount = smoothCount * cols;
    mesh.triangleCount = (smoothCount - 1) * (cols - 1) * 2;
    if (mesh.vertexCount > UINT16_MAX) {
        MemFree(smoothPts);
        return (Model){0};
    }
    mesh.vertices = (float *)MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = (float *)MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = (unsigned char *)MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = (unsigned short *)MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(smoothPts);
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }

    for (int i = 0; i < smoothCount; ++i) {
        Vector2 miter;
        float scale = 1.0f;
        if (i == 0) miter = MapSurface_SplineNormal(smoothPts, 0);
        else if (i == smoothCount - 1) miter = MapSurface_SplineNormal(smoothPts, smoothCount - 2);
        else {
            const Vector2 before = MapSurface_SplineNormal(smoothPts, i - 1);
            const Vector2 after = MapSurface_SplineNormal(smoothPts, i);
            const Vector2 join = Vector2Add(before, after);
            const float len = Vector2Length(join);
            miter = len > 0.0001f ? Vector2Scale(join, 1.0f / len) : after;
            const float denom = Vector2DotProduct(miter, after);
            scale = Clamp(1.0f / fmaxf(denom, 0.55f), 1.0f, 1.8f);
        }
        const Vector2 offset = Vector2Scale(miter, halfWidth * scale);
        const float flowAngle = atan2f(-miter.x, miter.y);
        for (int j = 0; j < cols; ++j) {
            const float u = -1.0f + 2.0f * (float)j / (float)(cols - 1);
            const int idx = i * cols + j;
            const float wx = smoothPts[i].x + offset.x * u;
            const float wz = smoothPts[i].y + offset.y * u;
            mesh.vertices[idx * 3 + 0] = wx;
            mesh.vertices[idx * 3 + 1] = surfaceY;
            mesh.vertices[idx * 3 + 2] = wz;
            const float bed = sampleHeight(wx, wz, ctx);
            const float depth = fmaxf(0.0f, surfaceY - bed);
            mesh.texcoords[idx * 2 + 0] = depth;
            mesh.texcoords[idx * 2 + 1] = flowAngle;
            const Color base = ColorLerp(shallowColor, deepColor, MapSurface_Smooth(0.02f, depthSpan, depth));
            mesh.colors[idx * 4 + 0] = base.r;
            mesh.colors[idx * 4 + 1] = base.g;
            mesh.colors[idx * 4 + 2] = base.b;
            mesh.colors[idx * 4 + 3] = 255;
        }
    }

    unsigned short *index = mesh.indices;
    for (int i = 0; i < smoothCount - 1; ++i) {
        for (int j = 0; j < cols - 1; ++j) {
            const unsigned short a = (unsigned short)(i * cols + j);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short c = (unsigned short)(a + cols);
            const unsigned short d = (unsigned short)(c + 1);
            // River offsets use the left normal, opposite to the road ribbon.
            *index++ = a; *index++ = b; *index++ = c;
            *index++ = b; *index++ = d; *index++ = c;
        }
    }
    MemFree(smoothPts);
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static inline bool MapSurface_GridCellWet(const float *depth, int i, int stride, float pad)
{
    return depth[i] > -pad || depth[i + 1] > -pad ||
           depth[i + stride] > -pad || depth[i + stride + 1] > -pad;
}

Model MapProp_CreateDepthWaterGrid(float minX, float maxX, float minZ, float maxZ,
                                   float stepMeters, float surfaceY, float shoreMargin,
                                   Color shallowColor, Color deepColor, float maxDepth,
                                   Vector2 flowDir,
                                   float (*sampleBed)(float x, float z, void *ctx), void *ctx)
{
    if (!sampleBed || !(maxX > minX) || !(maxZ > minZ) || !(stepMeters > 0.25f) ||
        !isfinite(surfaceY) || !isfinite(flowDir.x) || !isfinite(flowDir.y))
        return (Model){0};
    const float nx = ceilf((maxX - minX) / stepMeters);
    const float nz = ceilf((maxZ - minZ) / stepMeters);
    if (!(nx >= 1 && nx <= 512 && nz >= 1 && nz <= 512)) return (Model){0};
    const int cols = (int)nx, rows = (int)nz, stride = cols + 1;
    const int points = stride * (rows + 1);
    const float depthSpan = fmaxf(maxDepth, 0.25f);
    const float flowAngle = atan2f(-flowDir.x, flowDir.y);
    const float pad = fmaxf(shoreMargin, 0.15f);
    Mesh mesh = {0};
    float *depth = MemAlloc((unsigned int)points * sizeof(*depth));
    unsigned short *ids = MemAlloc((unsigned int)points * sizeof(*ids));
    if (!depth || !ids) goto grid_failed;

    // One sample per grid point. Both passes use this snapshot, including
    // holes in the height field. Invalid samples cannot activate a dry cell.
    memset(ids, 0, (size_t)points * sizeof(*ids));
    for (int r = 0; r <= rows; ++r) {
        const float z = r == rows ? maxZ : minZ + (float)r * stepMeters;
        for (int c = 0; c <= cols; ++c) {
            const float x = c == cols ? maxX : minX + (float)c * stepMeters;
            const float d = surfaceY - sampleBed(x, z, ctx);
            depth[r * stride + c] = isfinite(d) ? d : -INFINITY;
        }
    }

    int wetQuads = 0;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const int i = r * stride + c;
            if (!MapSurface_GridCellWet(depth, i, stride, pad)) continue;
            ++wetQuads;
            ids[i] = ids[i + 1] = ids[i + stride] = ids[i + stride + 1] = 1;
        }
    }
    if (!wetQuads) goto grid_failed;
    for (int i = 0; i < points; ++i) mesh.vertexCount += ids[i];
    if (mesh.vertexCount > UINT16_MAX) goto grid_failed;
    mesh.triangleCount = wetQuads * 2;
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) goto grid_failed;

    int vertex = 0;
    for (int r = 0; r <= rows; ++r) {
        const float z = r == rows ? maxZ : minZ + (float)r * stepMeters;
        for (int c = 0; c <= cols; ++c) {
            const int i = r * stride + c;
            if (!ids[i]) continue;
            const float d = fmaxf(0.0f, depth[i]);
            Color color = ColorLerp(shallowColor, deepColor, MapSurface_Smooth(0.02f, depthSpan, d));
            color.a = 255;
            mesh.vertices[3 * vertex] = c == cols ? maxX : minX + (float)c * stepMeters;
            mesh.vertices[3 * vertex + 1] = surfaceY;
            mesh.vertices[3 * vertex + 2] = z;
            mesh.texcoords[2 * vertex] = d;
            mesh.texcoords[2 * vertex + 1] = flowAngle;
            memcpy(mesh.colors + 4 * vertex, &color, sizeof(color));
            ids[i] = (unsigned short)vertex++;
        }
    }
    unsigned short *index = mesh.indices;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const int i = r * stride + c;
            if (!MapSurface_GridCellWet(depth, i, stride, pad)) continue;
            // Preserve the original diagonal and upward (+Y) winding.
            *index++ = ids[i];     *index++ = ids[i + stride]; *index++ = ids[i + 1];
            *index++ = ids[i + 1]; *index++ = ids[i + stride]; *index++ = ids[i + stride + 1];
        }
    }
    MemFree(depth);
    MemFree(ids);
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);

grid_failed:
    MemFree(depth);
    MemFree(ids);
    MemFree(mesh.vertices);
    MemFree(mesh.texcoords);
    MemFree(mesh.colors);
    MemFree(mesh.indices);
    return (Model){0};
}

Model MapProp_CreateBankRiver(const MapBankRiverConfig *cfg)
{
    if (!cfg || !cfg->bankX || !cfg->groundHeight || cfg->strips < 1 || cfg->rows < 2 ||
        (uint64_t)cfg->rows * ((uint64_t)cfg->strips + 1u) > UINT16_MAX)
        return (Model){0};
    Mesh mesh = {0};
    mesh.vertexCount = cfg->rows * (cfg->strips + 1);
    mesh.triangleCount = (cfg->rows - 1) * cfg->strips * 2;
    mesh.vertices = (float *)MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = (float *)MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = (unsigned char *)MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = (unsigned short *)MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }
    const float zStep = (cfg->maxZ - cfg->minZ) / (float)(cfg->rows - 1);
    const float depthSpan = cfg->depthSpan > 0.05f ? cfg->depthSpan : 1.9f;
    for (int row = 0; row < cfg->rows; ++row) {
        const float z = cfg->minZ + (float)row * zStep;
        const float bank = cfg->bankX(z, cfg->ctx) + cfg->bankOvershoot;
        const float tangent = cfg->bankTangent
            ? cfg->bankTangent(z, cfg->ctx)
            : (cfg->bankX(z + 0.5f, cfg->ctx) - cfg->bankX(z - 0.5f, cfg->ctx));
        for (int column = 0; column <= cfg->strips; ++column) {
            const int i = row * (cfg->strips + 1) + column;
            const float remaining = 1.0f - (float)column / (float)cfg->strips;
            const float x = Lerp(cfg->minX, bank, 1.0f - remaining * remaining);
            const float depth = fmaxf(0.0f, cfg->surfaceY - cfg->groundHeight(x, z, cfg->ctx));
            const Color base = ColorLerp(cfg->shallowColor, cfg->deepColor, MapSurface_Smooth(0.02f, depthSpan, depth));
            mesh.vertices[i * 3 + 0] = x;
            mesh.vertices[i * 3 + 1] = cfg->surfaceY;
            mesh.vertices[i * 3 + 2] = z;
            mesh.texcoords[i * 2 + 0] = depth;
            mesh.texcoords[i * 2 + 1] = tangent;
            mesh.colors[i * 4 + 0] = base.r;
            mesh.colors[i * 4 + 1] = base.g;
            mesh.colors[i * 4 + 2] = base.b;
            mesh.colors[i * 4 + 3] = 255;
        }
    }
    unsigned short *index = mesh.indices;
    for (int row = 0; row < cfg->rows - 1; ++row) {
        for (int col = 0; col < cfg->strips; ++col) {
            const unsigned short a = (unsigned short)(row * (cfg->strips + 1) + col);
            const unsigned short c = (unsigned short)(a + cfg->strips + 1);
            *index++ = a; *index++ = c; *index++ = (unsigned short)(a + 1);
            *index++ = (unsigned short)(a + 1); *index++ = c; *index++ = (unsigned short)(c + 1);
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

static float MapSurface_PaddyHash01(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x & 0xFFFFu) / 65535.0f;
}

// One seeded low breach per breachEvery metres along a ridge (Gaussian dip
// centred mid-interval), or 1.0 when breaches are disabled.
static float MapSurface_PaddyBreach(unsigned int seed, unsigned int ridge, float along, float breachEvery)
{
    if (!(breachEvery > 0.5f)) return 1.0f;
    const float phase = MapSurface_PaddyHash01(seed + ridge * 911u) * breachEvery;
    float ph = fmodf(along + phase, breachEvery);
    if (ph < 0.0f) ph += breachEvery;
    const float d = (ph - breachEvery * 0.5f) / 0.45f;
    return 1.0f - 0.62f * expf(-d * d);
}

Model MapProp_CreatePaddyDikes(const MapPaddyDikeConfig *cfg)
{
    if (!cfg || !cfg->groundHeight) return (Model){0};
    enum { BANDS = 5 };
    static const float lift[BANDS] = {-0.06f, 0.34f, 0.42f, 0.34f, -0.06f};
    const int ewCount = (cfg->ewRidgeZ && cfg->ewRidgeCount > 0 && cfg->ewSlices >= 2) ? cfg->ewRidgeCount : 0;
    const int nsCount = (cfg->nsRidgeX && cfg->nsRidgeCount > 0 && cfg->nsSlices >= 2) ? cfg->nsRidgeCount : 0;
    if (ewCount == 0 && nsCount == 0) return (Model){0};

    const int ewSlices = ewCount ? cfg->ewSlices : 0;
    const int nsSlices = nsCount ? cfg->nsSlices : 0;
    const uint64_t slices = (uint64_t)ewCount * ewSlices + (uint64_t)nsCount * nsSlices;
    if (slices > UINT16_MAX / BANDS) return (Model){0};
    const int ewVerts = ewCount * ewSlices * BANDS;
    const int nsVerts = nsCount * nsSlices * BANDS;
    const int ewMaxIdx = ewCount * (ewSlices - 1) * (BANDS - 1) * 6;
    const int nsMaxIdx = nsCount * (nsSlices - 1) * (BANDS - 1) * 6;
    Mesh mesh = {0};
    mesh.vertexCount = ewVerts + nsVerts;
    mesh.vertices = (float *)MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = (float *)MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.colors = (unsigned char *)MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = (unsigned short *)MemAlloc((unsigned int)(ewMaxIdx + nsMaxIdx) * sizeof(unsigned short));
    if (!mesh.vertices || !mesh.texcoords || !mesh.colors || !mesh.indices) {
        MemFree(mesh.vertices);
        MemFree(mesh.texcoords);
        MemFree(mesh.colors);
        MemFree(mesh.indices);
        return (Model){0};
    }

    const float invTex = 1.0f / (cfg->texMeters > 0.05f ? cfg->texMeters : 2.4f);
    unsigned short *index = mesh.indices;

    const unsigned int dikeSeed = cfg->seed ? cfg->seed : 0x51ab3u;
    const float crownJitter = Clamp(cfg->crownJitter, 0.0f, 0.5f);

    // 1. E-W main bunds
    for (int field = 0; field < ewCount; ++field) {
        float previous = 0.0f;
        for (int j = 0; j < cfg->ewSlices; ++j) {
            const float x = cfg->ewMinX + cfg->ewStepX * (float)j;
            const float z = cfg->ewRidgeZ[field] + 0.10f * sinf(x * 0.42f + (float)field);
            const float width = 0.28f + 0.03f * sinf(x * 0.65f + (float)field);
            const float taper = cfg->roadClearance
                ? MapSurface_Smooth(1.1f, 2.0f, cfg->roadClearance(x, z, cfg->ctx))
                : 1.0f;
            const float crownScale = 1.0f - crownJitter * MapSurface_PaddyHash01(dikeSeed + (unsigned int)field * 307u + (unsigned int)j * 17u);
            const float breach = MapSurface_PaddyBreach(dikeSeed, (unsigned int)field, (float)j * cfg->ewStepX, cfg->breachEvery);
            for (int b = 0; b < BANDS; ++b) {
                const int i = (field * cfg->ewSlices + j) * BANDS + b;
                const float bz = z + width * (float)(b - 2);
                const float baseY = cfg->groundHeight(x, bz, cfg->ctx);
                const float liftScale = (b == 2) ? crownScale * breach
                                      : (b == 1 || b == 3) ? (0.5f + 0.5f * crownScale) * (1.0f - 0.30f * (1.0f - breach))
                                                         : 1.0f;
                const float targetY = fmaxf(baseY, cfg->minFloorY) + Lerp(-0.045f, lift[b] * liftScale, taper);
                mesh.vertices[3 * i + 0] = x;
                mesh.vertices[3 * i + 1] = targetY;
                mesh.vertices[3 * i + 2] = bz;
                mesh.texcoords[2 * i + 0] = x * invTex;
                mesh.texcoords[2 * i + 1] = bz * invTex;
                const float patch = MapFlora_MeadowPatch(x, bz);
                const Color shoulder = ColorLerp((Color){58, 86, 42, 255}, (Color){82, 108, 52, 255}, patch);
                Color crown = ColorLerp((Color){122, 108, 72, 255}, (Color){148, 130, 88, 255}, patch);
                if (taper < 0.99f) crown = ColorLerp(crown, (Color){172, 152, 116, 255}, (1.0f - taper) * 0.55f); // worn clay at crossings
                const Color tint = (b == 2) ? crown : (b == 1 || b == 3) ? ColorLerp(shoulder, crown, 0.35f) : shoulder;
                memcpy(&mesh.colors[4 * i], &tint, sizeof(tint));
                if (!j || !b || (taper <= 0.0f && previous <= 0.0f)) continue;
                const unsigned short a = (unsigned short)(i - BANDS - 1);
                *index++ = a; *index++ = (unsigned short)(a + 1); *index++ = (unsigned short)(i - 1);
                *index++ = (unsigned short)(i - 1); *index++ = (unsigned short)(a + 1); *index++ = (unsigned short)i;
            }
            previous = taper;
        }
    }

    // 2. N-S perimeter & cross bunds
    for (int col = 0; col < nsCount; ++col) {
        float previous = 0.0f;
        for (int j = 0; j < cfg->nsSlices; ++j) {
            const float z = cfg->nsMinZ + cfg->nsStepZ * (float)j;
            const float x = cfg->nsRidgeX[col] + 0.09f * sinf(z * 0.36f + (float)col * 2.1f);
            const float width = (col == 1 ? 0.28f : 0.30f) + 0.025f * sinf(z * 0.58f + (float)col);
            const float taper = cfg->roadClearance
                ? MapSurface_Smooth(1.2f, 2.2f, cfg->roadClearance(x, z, cfg->ctx))
                : 1.0f;
            const float crownScale = 1.0f - crownJitter * MapSurface_PaddyHash01(dikeSeed + (unsigned int)col * 613u + (unsigned int)j * 23u);
            const float breach = MapSurface_PaddyBreach(dikeSeed, (unsigned int)col + 64u, (float)j * cfg->nsStepZ, cfg->breachEvery);
            for (int b = 0; b < BANDS; ++b) {
                const int i = ewVerts + (col * cfg->nsSlices + j) * BANDS + b;
                const float bx = x + width * (float)(b - 2);
                const float baseY = cfg->groundHeight(bx, z, cfg->ctx);
                const float liftScale = (b == 2) ? crownScale * breach
                                      : (b == 1 || b == 3) ? (0.5f + 0.5f * crownScale) * (1.0f - 0.30f * (1.0f - breach))
                                                         : 1.0f;
                const float targetY = fmaxf(baseY, cfg->minFloorY) + Lerp(-0.045f, lift[b] * liftScale, taper);
                mesh.vertices[3 * i + 0] = bx;
                mesh.vertices[3 * i + 1] = targetY;
                mesh.vertices[3 * i + 2] = z;
                mesh.texcoords[2 * i + 0] = bx * invTex;
                mesh.texcoords[2 * i + 1] = z * invTex;
                const float patch = MapFlora_MeadowPatch(bx, z);
                const Color shoulder = ColorLerp((Color){58, 86, 42, 255}, (Color){82, 108, 52, 255}, patch);
                Color crown = ColorLerp((Color){122, 108, 72, 255}, (Color){148, 130, 88, 255}, patch);
                if (taper < 0.99f) crown = ColorLerp(crown, (Color){172, 152, 116, 255}, (1.0f - taper) * 0.55f); // worn clay at crossings
                const Color tint = (b == 2) ? crown : (b == 1 || b == 3) ? ColorLerp(shoulder, crown, 0.35f) : shoulder;
                memcpy(&mesh.colors[4 * i], &tint, sizeof(tint));
                if (!j || !b || (taper <= 0.0f && previous <= 0.0f)) continue;
                const unsigned short a = (unsigned short)(i - BANDS - 1);
                *index++ = a; *index++ = (unsigned short)(i - 1); *index++ = (unsigned short)(a + 1);
                *index++ = (unsigned short)(i - 1); *index++ = (unsigned short)i; *index++ = (unsigned short)(a + 1);
            }
            previous = taper;
        }
    }

    mesh.triangleCount = (int)(index - mesh.indices) / 3;
    if (!mesh.triangleCount) {
        MemFree(mesh.vertices); MemFree(mesh.texcoords);
        MemFree(mesh.colors); MemFree(mesh.indices);
        return (Model){0};
    }
    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);
    if (model.materialCount > 0 && cfg->diffuseTex.id)
        SetMaterialTexture(&model.materials[0], MATERIAL_MAP_DIFFUSE, cfg->diffuseTex);
    return model;
}
