// Sea-of-clouds plane; included by map_props.c, not a standalone TU.
// Shader and textures are borrowed from ResourceManager. Mesh/model owned here.
typedef struct {
    unsigned int shaderId;
    const int *shaderLocs;
    int offset, bank, view, sky, haze, lightDir, lightCol, ambient, time, tiling, night;
    Vector3 lastOffset, lastView, lastSky, lastHaze, lastLightDir;
    Vector4 lastLightCol, lastAmbient;
    Vector2 lastTiling;
    float lastTime, lastNight;
    int lastBank;
    bool populated;
} CloudSeaUniformCache;
static CloudSeaUniformCache s_cloudUniforms;

void MapProp_InvalidateCloudSeaShaderCache(void)
{
    s_cloudUniforms = (CloudSeaUniformCache){0};
}

static bool CloudSea_Finite3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool CloudSea_ValidShader(Shader s)
{
    return s.id != 0 && s.id != rlGetShaderIdDefault() && s.locs != NULL;
}

static bool CloudSea_ValidModel(Model m)
{
    return m.meshCount > 0 && m.materialCount > 0 && m.meshes && m.materials &&
           m.meshMaterial && m.materials[0].maps;
}

static CloudSeaUniformCache *CloudSea_GetUniforms(Shader shader)
{
    CloudSeaUniformCache *c = &s_cloudUniforms;
    if (c->shaderId == shader.id && c->shaderLocs == shader.locs) return c;
    *c = (CloudSeaUniformCache){.shaderId=shader.id,.shaderLocs=shader.locs};
    c->offset = GetShaderLocation(shader, "u_cloudOffset");
    c->bank = GetShaderLocation(shader, "u_cloudBankEnabled");
    c->view = GetShaderLocation(shader, "u_viewPos");
    c->sky = GetShaderLocation(shader, "u_skyAmbient");
    c->haze = GetShaderLocation(shader, "u_hazeColor");
    c->lightDir = GetShaderLocation(shader, "lightDir");
    c->lightCol = GetShaderLocation(shader, "lightColor");
    c->ambient = GetShaderLocation(shader, "ambientColor");
    c->time = GetShaderLocation(shader, "u_time");
    c->tiling = GetShaderLocation(shader, "tiling");
    c->night = GetShaderLocation(shader, "u_nightFactor");
    return c;
}

static void CloudSea_Uniform(Shader shader, int loc, int type, const void *value,
                            void *previous, size_t size, bool populated)
{
    if (loc < 0) return;
    if (!populated || memcmp(previous, value, size) != 0) {
        SetShaderValue(shader, loc, value, type);
        memcpy(previous, value, size);
    }
}

MapCloudSea MapProp_CreateCloudSea(float width, float depth, float tileSize)
{
    MapCloudSea cloud = {0};
    if (!(width > 0.0f) || !(depth > 0.0f) || !isfinite(width) || !isfinite(depth))
        return cloud;
    float invTile = isfinite(tileSize) && tileSize > 1e-6f ? 1.0f/tileSize : 1.0f;
    cloud.tiling = (Vector2){width*invTile,depth*invTile};
    if (!isfinite(cloud.tiling.x) || !isfinite(cloud.tiling.y)) return (MapCloudSea){0};

    Shader shader = ResourceManager_LoadShader("maps/toolkit/shaders/cloud_sea.vs",
                                               "maps/toolkit/shaders/cloud_sea.fs");
    if (!CloudSea_ValidShader(shader)) {
        TraceLog(LOG_WARNING, "CloudSea: shader unavailable");
        return (MapCloudSea){0};
    }
    shader.locs[SHADER_LOC_VERTEX_NORMAL] = GetShaderLocationAttrib(shader,"vertexNormal");
    MapProp_InvalidateCloudSeaShaderCache();

    Texture2D noiseTex = ResourceManager_LoadTextureVariant(
        "assets/textures/cloud_noise.png", true, TEXTURE_FILTER_TRILINEAR, TEXTURE_WRAP_REPEAT);
    if (!noiseTex.id) {
        noiseTex = ResourceManager_LoadTexture("assets/textures/cloud_noise.png");
        if (noiseTex.id) {
            SetTextureWrap(noiseTex,TEXTURE_WRAP_REPEAT);
            SetTextureFilter(noiseTex,TEXTURE_FILTER_BILINEAR);
        }
    }
    if (!noiseTex.id) {
        TraceLog(LOG_WARNING, "CloudSea: cloud noise unavailable");
        return (MapCloudSea){0};
    }
    // Flat plane: no unnecessary subdivisions or CPU vertex animation.
    Mesh mesh = GenMeshPlane(width,depth,1,1);
    if (mesh.vertexCount <= 0) { UnloadMesh(mesh); return (MapCloudSea){0}; }
    cloud.model = LoadModelFromMesh(mesh);
    if (!CloudSea_ValidModel(cloud.model)) {
        UnloadModel(cloud.model);
        return (MapCloudSea){0};
    }
    cloud.model.materials[0].shader = shader;
    cloud.model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = noiseTex;
    cloud.size = (Vector2){width,depth};
    cloud.mistTexture = ResourceManager_LoadTextureVariant(
        "maps/toolkit/textures/island_mist_strip.png",true,TEXTURE_FILTER_TRILINEAR,TEXTURE_WRAP_REPEAT);
    cloud.ready = true;
    // Per-instance uniforms are supplied at draw time, never during creation.
    return cloud;
}

void MapProp_DrawCloudSea(const MapCloudSea *cloud, Vector3 worldCenter, float yOffset)
{
    if (!cloud || !cloud->ready || !CloudSea_ValidModel(cloud->model) ||
        !CloudSea_Finite3(worldCenter) || !isfinite(yOffset) ||
        !CloudSea_Finite3(camera.position)) return;
    Shader shader = cloud->model.materials[0].shader;
    if (!CloudSea_ValidShader(shader)) return;
    Vector3 pos = {worldCenter.x,worldCenter.y+yOffset,worldCenter.z};
    if (!CloudSea_Finite3(pos)) return;
    CloudSeaUniformCache *c = CloudSea_GetUniforms(shader);
    EnvFrameLighting frame = Environment_GetFrameLighting();
    // Keep legacy ambientColor distinct from the sky ambient.
    Vector4 ambient = ColorNormalize(Environment_GetAmbientColor());
    Vector4 sun = ColorNormalize(frame.sunColor);
    float intensity = isfinite(frame.sunIntensity) ? fmaxf(frame.sunIntensity,0.0f) : 1.0f;
    sun.x *= intensity; sun.y *= intensity; sun.z *= intensity;
    Vector4 sky = ColorNormalize(frame.skyAmbient), haze = ColorNormalize(frame.atmosphere.color);
    Vector3 skyRgb={sky.x,sky.y,sky.z}, hazeRgb={haze.x,haze.y,haze.z};
    double now=MapProp_GetRenderTime();
    // Same periodic UV cycle in live play and deterministic fixtures.
    float t=isfinite(now)?(float)fmod(now,1000.0):0.0f;
    if(t<0.0f)t+=1000.0f;
    float night=Environment_GetNightFactor();
    int bank=(cloud->mistReady || cloud->boundary.rect.z>0.0f)?1:0;

    // Retain the explicit shader scope and flush; custom Vulkan backends can
    // need it around uniform updates. Static uniforms are changed only when
    // necessary. Cache belongs exclusively to this shader; invalidate after reload.
    BeginShaderMode(shader);
#define CLOUD_UNIFORM(loc, type, val, last) \
    CloudSea_Uniform(shader,c->loc,type,&(val),&c->last,sizeof(val),c->populated)
    CLOUD_UNIFORM(offset, SHADER_UNIFORM_VEC3,pos,lastOffset);
    CLOUD_UNIFORM(tiling, SHADER_UNIFORM_VEC2,cloud->tiling,lastTiling);
    CLOUD_UNIFORM(lightDir, SHADER_UNIFORM_VEC3,frame.sunDirection,lastLightDir);
    CLOUD_UNIFORM(lightCol, SHADER_UNIFORM_VEC4,sun,lastLightCol);
    CLOUD_UNIFORM(ambient, SHADER_UNIFORM_VEC4,ambient,lastAmbient);
    CLOUD_UNIFORM(time, SHADER_UNIFORM_FLOAT,t,lastTime);
    CLOUD_UNIFORM(night, SHADER_UNIFORM_FLOAT,night,lastNight);
    CLOUD_UNIFORM(bank, SHADER_UNIFORM_INT,bank,lastBank);
    CLOUD_UNIFORM(view, SHADER_UNIFORM_VEC3,camera.position,lastView);
    CLOUD_UNIFORM(sky, SHADER_UNIFORM_VEC3,skyRgb,lastSky);
    CLOUD_UNIFORM(haze, SHADER_UNIFORM_VEC3,hazeRgb,lastHaze);
#undef CLOUD_UNIFORM
    c->populated=true;
    DrawModel(cloud->model,pos,1.0f,WHITE);
    rlDrawRenderBatchActive();
    EndShaderMode();
}

void MapProp_DrawIslandMist(const MapCloudSea *cloud, Vector3 worldCenter)
{
    if (!cloud || !cloud->ready || !cloud->mistReady || !CloudSea_Finite3(worldCenter) ||
        !CloudSea_ValidModel(cloud->mistModel)) return;
    Color sun=Environment_GetSunColor(), ambient=Environment_GetAmbientColor();
    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    float nf = Environment_GetNightFactor();
    float dayScale = 1.0f - 0.65f * nf;
    float r = fminf(255.0f, ((float)ambient.r * 0.55f + (float)atmos.color.r * 0.45f + (float)sun.r * 0.40f) * dayScale);
    float g = fminf(255.0f, ((float)ambient.g * 0.55f + (float)atmos.color.g * 0.45f + (float)sun.g * 0.40f) * dayScale);
    float b = fminf(255.0f, ((float)ambient.b * 0.55f + (float)atmos.color.b * 0.45f + (float)sun.b * 0.40f) * dayScale);
    Color tint={ (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    DrawModel(cloud->mistModel,worldCenter,1.0f,tint);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

void MapProp_UnloadCloudSea(MapCloudSea *cloud)
{
    if (!cloud) return;
    if (cloud->mistReady) UnloadModel(cloud->mistModel);
    if (cloud->ready) UnloadModel(cloud->model);
    // No unload of borrowed ResourceManager textures/shaders.
    *cloud=(MapCloudSea){0};
    MapProp_InvalidateCloudSeaShaderCache();
}
