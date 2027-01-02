// Generalized 3D Debris System (Fallen Leaves, Scree Pebbles, Twigs, Moss Patches)
// Included into map_props.c — not a standalone compilation unit.

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <limits.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#include "maps/toolkit/map_debris_mesh.inl"
#ifndef __ANDROID__
#include "core/granular/granular_sim.h"
#endif

static float Debris_Random(uint32_t key)
{
    key ^= key >> 16;
    key *= 0x7feb352du;
    key ^= key >> 15;
    key *= 0x846ca68bu;
    return (float)((key ^ (key >> 16)) >> 8) * (1.0f / 16777216.0f);
}

static uint32_t Debris_Key(MapDebrisPlacement p)
{
    uint32_t x, z;
    memcpy(&x, &p.position.x, sizeof(x));
    memcpy(&z, &p.position.z, sizeof(z));
    return x * 0x9e3779b9u ^ z * 0x85ebca6bu ^ p.type;
}

static Color Debris_Palette(int type, float variation)
{
    static const Color palette[][2] = {
        {{119,73,39,255}, {212,166,78,255}},
        {{94,91,85,255}, {178,166,143,255}},
        {{81,55,39,255}, {143,106,69,255}},
        {{63,80,43,255}, {124,140,70,255}},
    };
    return ColorLerp(palette[type][0], palette[type][1], variation);
}

static bool Debris_Seat(MapDebrisPlacement *p, Vector2 *normalXZ, MapDebrisConfig cfg)
{
    Vector3 point = p->position, n = {0,1,0};
    if (!isfinite(point.x) || !isfinite(point.y) || !isfinite(point.z) ||
        !isfinite(p->rotationDeg) || !isfinite(p->scale) || p->scale <= 0) return false;
    if (cfg.sampleSurface) {
        if (!cfg.sampleSurface(point.x,point.z,&point,&n)) return false;
    } else if (cfg.ground) {
        if (!MapProp_SampleGroundSurface(cfg.ground,cfg.worldCenter,point.x,point.z,&point,&n)) return false;
        // The habitat query returns a smooth normal. Fit the support plane
        // over the actual footprint, including either side of a mesh diagonal.
        float r = 0.036f * p->scale;
        Vector3 a,b,c,d;
        if (!MapProp_SampleGroundSurface(cfg.ground,cfg.worldCenter,point.x-r,point.z,&a,NULL) ||
            !MapProp_SampleGroundSurface(cfg.ground,cfg.worldCenter,point.x+r,point.z,&b,NULL) ||
            !MapProp_SampleGroundSurface(cfg.ground,cfg.worldCenter,point.x,point.z-r,&c,NULL) ||
            !MapProp_SampleGroundSurface(cfg.ground,cfg.worldCenter,point.x,point.z+r,&d,NULL)) return false;
        n = (Vector3){a.y-b.y, 2*r, c.y-d.y};
    }
    n = Vector3Normalize(n);
    if (!isfinite(point.y) || !(n.y >= (p->type == MAP_DEBRIS_PEBBLE ? 0.62f : 0.76f))) return false;
    if (cfg.dem && MapDem_GetWaterInfo(cfg.dem,cfg.ground,point.x,point.z,NULL,NULL)) return false;
    p->position = point;
    *normalXZ = (Vector2){n.x,n.z};
    return true;
}

MapDebrisSystem MapProp_CreateDebrisSystem(const MapDebrisPlacement *placements, int count,
    const MapGroundSurface *ground, Vector3 worldCenter, float drawDistance)
{
    return MapProp_CreateDebrisSystemEx(placements,count,(MapDebrisConfig){
        .ground = ground, .worldCenter = worldCenter, .drawDistance = drawDistance});
}

MapDebrisSystem MapProp_CreateDebrisSystemEx(const MapDebrisPlacement *placements, int count,
                                           MapDebrisConfig cfg)
{
    MapDebrisSystem debris = {0};
    const unsigned int copies = cfg.scatterChips ? 4u : 1u;
    if (!placements || count <= 0 || (size_t)count > UINT_MAX / sizeof(*placements) / copies ||
        (MapProp_GetSkipMask() & MAP_SKIP_DEBRIS)) return debris;

    const unsigned int capacity = count * copies;
    debris.style = cfg.style;
    debris.drawDistance = isfinite(cfg.drawDistance) && cfg.drawDistance > 5 ? cfg.drawDistance : 35;
    debris.placements = MemAlloc(capacity * sizeof(*placements));
    debris.normalXZ = MemAlloc(capacity * sizeof(Vector2));
    const float scaleXZ = cfg.scaleXZ > 0 ? cfg.scaleXZ : 1;
    int writeCursor = 0;
    if (debris.placements && debris.normalXZ) {
        for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; t++) {
            for (int i = 0; i < count; ++i) {
                MapDebrisPlacement p = placements[i];
                if (p.type != t) continue;
                const uint32_t key = Debris_Key(p);
                p.position.x *= scaleXZ;
                p.position.z *= scaleXZ;
                if (!Debris_Seat(&p,&debris.normalXZ[writeCursor],cfg)) continue;
                if (!p.color.a || (p.color.r == 255 && p.color.g == 255 && p.color.b == 255))
                    p.color = Debris_Palette(t,Debris_Random(key));
                debris.placements[writeCursor++] = p;
                if (!cfg.scatterChips || t != MAP_DEBRIS_PEBBLE) continue;
                // Loose chips trail an eroding parent. Sample each separately,
                // so deposits do not bridge a ridge or spill into water.
                int chips = (int)(4 * Debris_Random(key+1));
                for (int j = 0; j < chips; ++j) {
                    MapDebrisPlacement chip = p;
                    uint32_t h = key + 7*j;
                    float angle = p.rotationDeg*DEG2RAD + 2.4f*j + Debris_Random(h+2);
                    float radius = (0.079f + 0.10f*Debris_Random(h+3))*p.scale;
                    chip.position.x += radius*cosf(angle);
                    chip.position.z += radius*sinf(angle);
                    chip.rotationDeg = 360*Debris_Random(h+4);
                    chip.scale *= 0.21f + 0.32f*Debris_Random(h+5);
                    if (Debris_Seat(&chip,&debris.normalXZ[writeCursor],cfg))
                        debris.placements[writeCursor++] = chip;
                }
            }
        }
    }
    debris.placementCount = writeCursor;
    if (!writeCursor) {
        MemFree(debris.placements);
        MemFree(debris.normalXZ);
        return (MapDebrisSystem){0};
    }
    Shader shader = Nature_GetShader(false);
    bool needed[MAP_DEBRIS_TYPE_COUNT] = {0};
    for (int i = 0; i < writeCursor; ++i) needed[debris.placements[i].type] = true;
    for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; ++t) {
        if (!needed[t]) continue;
        Mesh mesh = {0};
        switch (t) {
            case MAP_DEBRIS_LEAF: mesh = Debris_BuildLeafMesh(); break;
            case MAP_DEBRIS_PEBBLE: mesh = Debris_BuildDomeMesh(t); break;
            case MAP_DEBRIS_TWIG: mesh = Debris_BuildTwigMesh(); break;
            case MAP_DEBRIS_MOSS: mesh = Debris_BuildDomeMesh(t); break;
        }
        if (!mesh.vertices || mesh.vertexCount <= 0) continue;
        Model model = Nature_ModelFromMesh(mesh, shader);
        if (model.meshCount > 0 && model.meshes) {
            debris.models[t] = model;
            debris.modelLoaded[t] = true;
        }
    }

    // Build GPU RGBA32F instance textures per debris type (2 texels per instance)
    int cursor = 0;
    for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; t++)
    {
        int typeCount = 0;
        while (cursor + typeCount < debris.placementCount && debris.placements[cursor + typeCount].type == t)
            typeCount++;
        debris.instanceCounts[t] = typeCount;
        if (typeCount > 0 && debris.modelLoaded[t])
        {
            int rows = 1 + (typeCount - 1) / 256;
            const size_t rowBytes = 512u * 4u * sizeof(float);
            if ((size_t)rows > UINT_MAX / rowBytes) { cursor += typeCount; continue; }
            const size_t bytes = (size_t)rows * rowBytes;
            float *pixels = (float *)MemAlloc((unsigned int)bytes);
            if (pixels)
            {
                size_t used = (size_t)typeCount * 8u * sizeof(float);
                if (used < bytes) memset((unsigned char *)pixels + used, 0, bytes - used);
                for (int k = 0; k < typeCount; k++)
                {
                    const MapDebrisPlacement *p = &debris.placements[cursor + k];
                    float s = p->scale;
                    int packedRGB = ((int)p->color.r << 16) | ((int)p->color.g << 8) | (int)p->color.b;
                    size_t b = (size_t)k * 8u;
                    pixels[b + 0] = p->position.x;
                    pixels[b + 1] = p->position.y;
                    pixels[b + 2] = p->position.z;
                    pixels[b + 3] = p->rotationDeg * DEG2RAD;
                    pixels[b + 4] = s;
                    pixels[b + 5] = (float)packedRGB;
                    pixels[b + 6] = debris.normalXZ[cursor + k].x;
                    pixels[b + 7] = debris.normalXZ[cursor + k].y;
                }
                Image instImg = {
                    .data = pixels,
                    .width = 512,
                    .height = rows,
                    .mipmaps = 1,
                    .format = PIXELFORMAT_UNCOMPRESSED_R32G32B32A32,
                };
                debris.instanceTextures[t] = LoadTextureFromImage(instImg);
                debris.instanceData[t] = pixels;
                if (debris.instanceTextures[t].id != 0)
                {
                    SetTextureFilter(debris.instanceTextures[t], TEXTURE_FILTER_POINT);
                    SetTextureWrap(debris.instanceTextures[t], TEXTURE_WRAP_CLAMP);
                }
            }
        }
        cursor += typeCount;
    }

    debris.contactQuad = Nature_AllocMesh(6);
    if (debris.contactQuad.vertices) {
        static const Vector2 corners[] = {{-1,-1},{-1,1},{1,1},{1,1},{1,-1},{-1,-1}};
        for (int i = 0; i < 6; ++i)
            Nature_SetVertex(&debris.contactQuad,i,(Vector3){corners[i].x,0,corners[i].y},
                             (Vector3){0,1,0},-1,0,WHITE);
        UploadMesh(&debris.contactQuad,false);
    }
    TraceLog(LOG_INFO, "MAP_DEBRIS: leaves=%d stones=%d twigs=%d moss=%d style=%d",
             debris.instanceCounts[0], debris.instanceCounts[1], debris.instanceCounts[2],
             debris.instanceCounts[3], cfg.style);
    debris.ready = true;
    return debris;
}

#ifndef __ANDROID__
// Indices refer to the compact, type-sorted placements. Scale zero removes
// exactly the grains accepted by the simulation, including in the CPU fallback.
static void Debris_Wake(void *ctx, const int *indices, int count)
{
    MapDebrisSystem *debris = ctx;
    bool dirty[MAP_DEBRIS_TYPE_COUNT] = {0};
    for (int i = 0; i < count; ++i) {
        int k = indices[i];
        if (k < 0 || k >= debris->placementCount) continue;
        MapDebrisPlacement *p = &debris->placements[k];
        p->scale = 0;
        for (int t = 0; t < p->type; ++t) k -= debris->instanceCounts[t];
        if (debris->instanceTextures[p->type].id) {
            debris->instanceData[p->type][8*k+4] = 0;
            dirty[p->type] = true;
        }
    }
    for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; ++t)
        if (dirty[t]) UpdateTexture(debris->instanceTextures[t],debris->instanceData[t]);
}
#endif

void MapProp_EnableDebrisInteraction(MapDebrisSystem *debris)
{
#ifndef __ANDROID__
    if (!debris || !debris->ready || debris->interactive ||
        debris->placementCount > GRANULAR_MAP_BED_MAX) return;
    GranularGrainState *grains = MemAlloc(debris->placementCount * sizeof(*grains));
    if (!grains) return;
    for (int i = 0; i < debris->placementCount; ++i) {
        const MapDebrisPlacement p = debris->placements[i];
        uint32_t id = GRANULAR_MAT_COARSE_GRAVEL;
        if (p.type == MAP_DEBRIS_LEAF) id = p.color.g > p.color.r ? GRANULAR_MAT_FRESH_LEAF : GRANULAR_MAT_DRY_LEAF;
        else if (p.type == MAP_DEBRIS_TWIG) id = GRANULAR_MAT_DRY_TWIG;
        else if (debris->style == MAP_DEBRIS_ARID && p.scale < 0.88f) id = GRANULAR_MAT_LOESS_SOIL;
        grains[i] = (GranularGrainState){
            .position = p.position, .seed = Debris_Random(Debris_Key(p)),
            .radius = Clamp(0.024f*p.scale,0.009f,0.08f), .lifetime = 999, .materialId = id};
        grains[i].position.y += grains[i].radius;
    }
    debris->interactive = GranularSim_SeedExternalMapBed(grains,debris->placementCount,Debris_Wake,debris) > 0;
    MemFree(grains);
#else
    (void)debris;
#endif
}

typedef struct
{
    int contact;
    int style;
    int ids;
    int instTex;
    int drawDistSq;
} DebrisShaderLocs;

static Shader s_debrisInstancedShaders[2] = {0};
static DebrisShaderLocs s_debrisLocs[2] = {
    {-1, -1, -1, -1, -1},
    {-1, -1, -1, -1, -1},
};
static bool s_debrisInstShaderLoaded[2] = {false, false};

static Shader Debris_GetInstancedShader(bool noVfx, const DebrisShaderLocs **outLocs)
{
    const int slot = noVfx ? 1 : 0;
    if (!s_debrisInstShaderLoaded[slot])
    {
        s_debrisInstShaderLoaded[slot] = true;
        Shader sh = ResourceManager_LoadShaderVariant(
            "maps/toolkit/shaders/debris_instanced.vs",
            "maps/toolkit/shaders/debris.fs",
            noVfx ? "#define DEBRIS_NO_VFX_LIGHTS 1\n" : NULL);
        s_debrisInstancedShaders[slot] = sh;
        if (sh.id != 0 && sh.id != rlGetShaderIdDefault() && sh.locs)
        {
            sh.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(sh, "colDiffuse");
            s_debrisLocs[slot].contact = GetShaderLocation(sh, "u_contactType");
            s_debrisLocs[slot].style = GetShaderLocation(sh, "u_debrisStyle");
            s_debrisLocs[slot].ids = GetShaderLocation(sh, "u_debrisIds");
            s_debrisLocs[slot].instTex = GetShaderLocation(sh, "u_debrisInstanceTex");
            s_debrisLocs[slot].drawDistSq = GetShaderLocation(sh, "u_debrisDrawDistSq");
            if (!noVfx) VFXLight_RegisterShader(sh);
            MapShadow_ConfigureShader(sh);
        }
    }
    if (outLocs) *outLocs = &s_debrisLocs[slot];
    return s_debrisInstancedShaders[slot];
}

// Preserve texture indices (including Debris_Wake holes) and alpha draw order.
// A bounded uniform list avoids changing instance textures inside the render pass.
enum { DEBRIS_BATCH_SIZE = 64 * 4 };

static int Debris_GatherIds(const MapDebrisPlacement *items, int count, int *cursor,
                            Vector3 eye, float distanceSq, const MapPropViewFrustum *frustum,
                            float seismic, int *ids)
{
    int n = 0;
    while (*cursor < count && n < DEBRIS_BATCH_SIZE) {
        const int id = (*cursor)++;
        const MapDebrisPlacement *p = &items[id];
        if (p->scale <= 0.0f) continue;
        const Vector3 delta = Vector3Subtract(p->position, eye);
        if (Vector3DotProduct(delta, delta) > distanceSq * 1.00001f) continue;
        // Mesh and contact extents including 1.18x stretch, projected sun offset
        // and seat bias. Plane rotation and distance fading cannot grow the sphere.
        const float radius = 0.20f * p->scale + 0.002f + seismic;
        if (MapProp_FrustumCullsSphere(frustum, p->position, radius)) continue;
        ids[n++] = id;
    }
    return n;
}

static void Debris_DrawVisible(Shader instShader, int idsLoc,
                               const MapDebrisSystem *debris, int type, int vertices,
                               Vector3 eye, float distanceSq, const MapPropViewFrustum *frustum,
                               float seismic)
{
    const MapDebrisPlacement *items = debris->placements;
    for (int t = 0; t < type; ++t) items += debris->instanceCounts[t];
    int ids[DEBRIS_BATCH_SIZE] = {0};
    int cursor = 0, n;
    while ((n = Debris_GatherIds(items, debris->instanceCounts[type], &cursor, eye,
                                 distanceSq, frustum, seismic, ids)) > 0) {
        SetShaderValueV(instShader, idsLoc, ids, SHADER_UNIFORM_IVEC4, (n + 3) / 4);
        rlDrawVertexArrayInstanced(0, vertices, n);
    }
}

void MapProp_DrawDebrisSystem(const MapDebrisSystem *debris, Vector3 cameraPosition)
{
    if (!debris || !debris->ready || debris->placementCount <= 0 || !debris->placements)
        return;

    bool drawn[MAP_DEBRIS_TYPE_COUNT] = {0};
    const DebrisShaderLocs *dLocs = NULL;
    Shader instShader = Debris_GetInstancedShader(!VFXLight_HasActiveOrDebug(), &dLocs);
    if (instShader.id != 0 && instShader.id != rlGetShaderIdDefault() &&
        instShader.locs && instShader.locs[SHADER_LOC_MATRIX_MVP] >= 0 &&
        dLocs && dLocs->instTex >= 0 && dLocs->ids >= 0 && dLocs->drawDistSq >= 0)
    {
        MapPropViewFrustum view;
        const MapPropViewFrustum *frustum = MapProp_BuildViewFrustum(&view) ? &view : NULL;
        const float seismic = Nature_CasterSeismicAmplitude();
        Nature_BeginWindReceiverShader(instShader);
        // Direct instanced draws bypass DrawMesh's material upload. Instance
        // and vertex colors already contain the full debris tint.
        const Vector4 white = {1.0f, 1.0f, 1.0f, 1.0f};
        if (instShader.locs[SHADER_LOC_COLOR_DIFFUSE] >= 0)
            SetShaderValue(instShader, instShader.locs[SHADER_LOC_COLOR_DIFFUSE], &white, SHADER_UNIFORM_VEC4);
        Nature_UpdateShader(instShader, (float)fmod(MapProp_GetRenderTime(), 3600.0), (Vector2){1.0f, 0.0f}, 0.0f,
                            false, 0.0f, NATURE_WIND_RESPONSE_STATIC);
        const NatureShaderLocs *locs = Nature_GetCachedLocs(instShader);
        if (locs->viewPos >= 0)
            SetShaderValue(instShader, locs->viewPos, &cameraPosition, SHADER_UNIFORM_VEC3);
        float maxDistSq = debris->drawDistance * debris->drawDistance;
        if (dLocs->drawDistSq >= 0)
            SetShaderValue(instShader, dLocs->drawDistSq, &maxDistSq, SHADER_UNIFORM_FLOAT);
        if (dLocs->instTex >= 0)
        {
            int unit0 = 0;
            SetShaderValue(instShader, dLocs->instTex, &unit0, SHADER_UNIFORM_INT);
        }

        const int style = debris->style;
        if (dLocs->style >= 0)
            SetShaderValue(instShader, dLocs->style, &style, SHADER_UNIFORM_INT);
        // Direct VAO draws also bypass DrawMesh's shadow texture attachments.
        const int shadowLocs[] = {instShader.locs[SHADER_LOC_MAP_OCCLUSION],instShader.locs[SHADER_LOC_MAP_HEIGHT]};
        const unsigned int shadowIds[] = {EnvShadow_GetShadowMap().id,EnvShadow_GetStaticShadowMap().id};
        for (int i = 0; i < 2; ++i) {
            const int unit = 4+i;
            rlActiveTextureSlot(unit);
            rlEnableTexture(shadowIds[i] ? shadowIds[i] : rlGetTextureIdDefault());
            SetShaderValue(instShader,shadowLocs[i],&unit,SHADER_UNIFORM_INT);
        }
        rlActiveTextureSlot(0);
        Matrix mvp = MatrixMultiply(MatrixMultiply(rlGetMatrixTransform(), rlGetMatrixModelview()), rlGetMatrixProjection());
        SetShaderValueMatrix(instShader, instShader.locs[SHADER_LOC_MATRIX_MVP], mvp);

        for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; t++)
        {
            if (!debris->modelLoaded[t] || debris->instanceCounts[t] <= 0 || debris->instanceTextures[t].id == 0)
                continue;
            const Mesh *mesh = &debris->models[t].meshes[0];
            bool needTwoSided = (t == MAP_DEBRIS_LEAF || t == MAP_DEBRIS_TWIG);
            rlDrawRenderBatchActive();
            if (needTwoSided) rlDisableBackfaceCulling();
            else rlEnableBackfaceCulling();

            rlActiveTextureSlot(0);
            rlEnableTexture(debris->instanceTextures[t].id);
            if (!rlEnableVertexArray(mesh->vaoId)) continue;
            Debris_DrawVisible(instShader, dLocs->ids, debris, t, mesh->vertexCount, cameraPosition, maxDistSq, frustum, seismic);
            rlDisableVertexArray();
            drawn[t] = true;
        }
        // Sub-texel pieces need local contact even outside the sun cascade.
        // Draw after opaque surfaces, retaining the terrain depth for GTAO.
        if (debris->contactQuad.vaoId && dLocs->contact >= 0) {
            // fragSeat in debris_instanced.vs fades to 0 by 22 m (484 m^2).
            float contactDistSq = fminf(maxDistSq, 484.0f);
            SetShaderValue(instShader, dLocs->drawDistSq, &contactDistSq, SHADER_UNIFORM_FLOAT);
            rlDisableBackfaceCulling();
            rlDisableDepthMask();
            BeginBlendMode(BLEND_MULTIPLIED);
            for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; ++t) {
                if (!drawn[t]) continue;
                SetShaderValue(instShader, dLocs->contact, &t, SHADER_UNIFORM_INT);
                rlActiveTextureSlot(0);
                rlEnableTexture(debris->instanceTextures[t].id);
                if (!rlEnableVertexArray(debris->contactQuad.vaoId)) continue;
                Debris_DrawVisible(instShader, dLocs->ids, debris, t, 6, cameraPosition, contactDistSq, frustum, seismic);
                rlDisableVertexArray();
            }
            EndBlendMode();
            rlEnableDepthMask();
        }
        rlDisableTexture();
        for (int i = 4; i <= 5; ++i) {
            rlActiveTextureSlot(i);
            rlDisableTexture();
        }
        rlActiveTextureSlot(0);
        rlEnableBackfaceCulling();
        Nature_EndWindReceiverShader();
    }

    bool needsFallback = false;
    for (int t = 0; t < MAP_DEBRIS_TYPE_COUNT; ++t)
        if (!drawn[t] && debris->modelLoaded[t] && debris->instanceCounts[t] > 0)
            needsFallback = true;
    if (!needsFallback) return;

    Shader shader = Nature_GetShader(false);
    Nature_BeginWindReceiverShader(shader);
    Nature_UpdateShader(shader, (float)fmod(MapProp_GetRenderTime(), 3600.0), (Vector2){1.0f, 0.0f}, 0.0f,
                        false, 0.0f, NATURE_WIND_RESPONSE_STATIC);
    const NatureShaderLocs *locs = Nature_GetCachedLocs(shader);
    if (locs->viewPos >= 0)
    {
        SetShaderValue(shader, locs->viewPos, &cameraPosition, SHADER_UNIFORM_VEC3);
    }

    Nature_RefreshFrustumCache();

    float maxDist = debris->drawDistance;
    float maxDistSq = maxDist * maxDist;
    bool cullingDisabled = false;

    for (int i = 0; i < debris->placementCount; i++)
    {
        const MapDebrisPlacement *p = &debris->placements[i];
        if (p->scale <= 0 || p->type >= MAP_DEBRIS_TYPE_COUNT || drawn[p->type] || !debris->modelLoaded[p->type])
            continue;

        float dx = p->position.x - cameraPosition.x;
        float dy = p->position.y - cameraPosition.y;
        float dz = p->position.z - cameraPosition.z;
        float distSq = dx * dx + dy * dy + dz * dz;
        if (distSq > maxDistSq)
            continue;
        // Conservative radius including the longest twig and instance scale.
        if (!Nature_IsChunkVisible(p->position, fmaxf(0.35f, p->scale * 0.16f)))
            continue;

        // Closed convex pebbles & moss domes can keep backface culling enabled; flat leaves/twigs disable it
        bool needTwoSided = (p->type == MAP_DEBRIS_LEAF || p->type == MAP_DEBRIS_TWIG);
        if (needTwoSided != cullingDisabled)
        {
            rlDrawRenderBatchActive();
            if (needTwoSided)
                rlDisableBackfaceCulling();
            else
                rlEnableBackfaceCulling();
            cullingDisabled = needTwoSided;
        }

        Model model = debris->models[p->type];
        float s = p->scale;
        Vector3 scale = {s, s, s};
        const Vector2 xz = debris->normalXZ[i];
        const Vector3 axis = {xz.y,0,-xz.x};
        model.transform = MatrixRotateY(p->rotationDeg*DEG2RAD);
        const float tilt = asinf(Clamp(Vector2Length(xz),0,1));
        DrawModelEx(model, p->position, tilt > 0 ? Vector3Normalize(axis) : (Vector3){0,1,0},
                    tilt*RAD2DEG, scale, p->color);
    }

    if (cullingDisabled) {
        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
    }
    Nature_EndWindReceiverShader();
}

void MapProp_DrawDebrisShadowCasters(const MapDebrisSystem *debris)
{
    if (!debris || !debris->ready)
        return;
}

void MapProp_UnloadDebrisSystem(MapDebrisSystem *debris)
{
    if (!debris || !debris->ready)
        return;
#ifndef __ANDROID__
    if (debris->interactive) GranularSim_ClearMapBed();
#endif
    debris->interactive = false;
    if (debris->contactQuad.vertices) UnloadMesh(debris->contactQuad);
    debris->contactQuad = (Mesh){0};
    for (int i = 0; i < MAP_DEBRIS_TYPE_COUNT; i++)
    {
        if (debris->modelLoaded[i])
        {
            UnloadModel(debris->models[i]);
            debris->modelLoaded[i] = false;
        }
        if (debris->instanceTextures[i].id != 0)
        {
            UnloadTexture(debris->instanceTextures[i]);
            debris->instanceTextures[i] = (Texture2D){0};
        }
        MemFree(debris->instanceData[i]);
        debris->instanceData[i] = NULL;
        debris->instanceCounts[i] = 0;
    }
    MemFree(debris->normalXZ);
    debris->normalXZ = NULL;
    if (debris->placements)
    {
        MemFree(debris->placements);
        debris->placements = NULL;
    }
    debris->placementCount = 0;
    debris->ready = false;
}

int MapProp_AppendScatteredDebris(MapDebrisPlacement *outItems, int currentCount, int capacity,
                                  const MapGroundSurface *ground, Vector3 groundCenter,
                                  const MapDemIsland *dem,
                                  const unsigned char *shoreField, int shoreW, int shoreH,
                                  float mapWidth, float mapDepth,
                                  MapDebrisScatterConfig cfg)
{
    if (!outItems || currentCount < 0 || capacity <= currentCount || !ground || !ground->ready)
        return currentCount;
    const int target = (cfg.targetCount > 0) ? cfg.targetCount : (capacity - currentCount);
    const int maxOut = (currentCount + target < capacity) ? (currentCount + target) : capacity;
    const int maxAttempts = (cfg.maxAttempts > 0) ? cfg.maxAttempts : (target * 4);
    const float margin = (cfg.margin > 0.0f) ? cfg.margin : 12.0f;
    const float minNormalY = (cfg.minNormalY > 0.0f) ? cfg.minNormalY : 0.72f;
    const float scaleMin = (cfg.scaleMin > 0.0f) ? cfg.scaleMin : 0.55f;
    const float scaleMax = (cfg.scaleMax >= scaleMin) ? cfg.scaleMax : (scaleMin + 0.85f);
    const unsigned int seed = cfg.seed ? cfg.seed : 0x51A7D3B1u;
    const float spanX = fmaxf(mapWidth - margin * 2.0f, 1.0f);
    const float spanZ = fmaxf(mapDepth - margin * 2.0f, 1.0f);

    int count = currentCount;
    for (int i = 0; i < maxAttempts && count < maxOut; ++i) {
        const unsigned int h = (unsigned int)i * 747796405u + seed;
        const float u = (float)((h ^ (h >> 15)) & 0xFFFFu) / 65536.0f;
        const float v = (float)(((h * 1664525u + 1013904223u) >> 16) & 0xFFFFu) / 65536.0f;
        const float grain = (float)(((h * 22695477u + 1u) >> 16) & 0xFFFFu) / 65536.0f;
        const float x = margin + u * spanX;
        const float z = margin + v * spanZ;

        if (cfg.useShoreBand && shoreField && shoreW >= 2 && shoreH >= 2) {
            const float shore = MapFlora_EvaluateSignedShore(shoreField, shoreW, shoreH,
                                                             mapWidth, mapDepth, x, z);
            if (shore < cfg.minShoreMeters || shore > cfg.maxShoreMeters) continue;
        }
        Vector3 p, n;
        if (!MapProp_SampleGroundSurface(ground, groundCenter, x, z, &p, &n)) continue;
        if (n.y < minNormalY || p.y < cfg.minGroundY) continue;
        if (dem && MapDem_GetWaterInfo(dem, ground, x, z, NULL, NULL)) continue;
        if (cfg.excludeFn && cfg.excludeFn(x, z, cfg.excludeCtx)) continue;

        Color c = (cfg.colorA.a > 0 && cfg.colorB.a > 0)
            ? ColorLerp(cfg.colorA, cfg.colorB, grain)
            : (Color){0};
        outItems[count++] = (MapDebrisPlacement){
            .position = p,
            .rotationDeg = 360.0f * u,
            .scale = scaleMin + grain * (scaleMax - scaleMin),
            .color = c,
            .type = cfg.type,
        };
    }
    return count;
}

int MapProp_AppendPathDebris(MapDebrisPlacement *outItems, int currentCount, int capacity,
                             const MapSurfacePathSegment *paths, int pathCount,
                             unsigned int seed, float pebblesPerMeter, float litterPerMeter)
{
    if (!outItems || currentCount < 0 || capacity <= currentCount || !paths || pathCount <= 0)
        return currentCount;
    const unsigned int baseSeed = seed ? seed : 0x2C1B3C6Du;
    int count = currentCount;
    for (int i = 0; i < pathCount && count < capacity; ++i) {
        const Vector2 a = paths[i].a;
        const Vector2 b = paths[i].b;
        const float dx = b.x - a.x;
        const float dz = b.y - a.y;
        const float len = hypotf(dx, dz);
        if (len < 0.25f) continue;
        const float nx = -dz / len;
        const float nz = dx / len;
        const float hw = fmaxf(paths[i].halfWidth, 0.4f);

        const int pebbleTarget = (pebblesPerMeter > 0.0f) ? (int)floorf(len * pebblesPerMeter) : 0;
        for (int j = 0; j < pebbleTarget && count < capacity; ++j) {
            const uint32_t k = baseSeed ^ ((uint32_t)i * 73856093u) ^ ((uint32_t)j * 19349663u);
            const float u = Debris_Random(k + 11u);
            const float v = Debris_Random(k + 29u);
            const float w = Debris_Random(k + 53u);
            const float r = Debris_Random(k + 79u);
            const float side = (v - 0.5f) * 2.0f;
            // Bias slightly toward track edges & shoulders so stones frame ruts naturally.
            const float across = copysignf(powf(fabsf(side), 0.72f), side) * hw * 1.08f;
            float scale = 0.56f + 0.64f * w;
            if (r < 0.18f) scale *= 2.0f + 0.60f * Debris_Random(k + 101u);
            outItems[count++] = (MapDebrisPlacement){
                .position = {a.x + dx * u + nx * across, 0.0f, a.y + dz * u + nz * across},
                .rotationDeg = 360.0f * Debris_Random(k + 131u),
                .scale = scale,
                .type = MAP_DEBRIS_PEBBLE,
            };
        }

        const int litterTarget = (litterPerMeter > 0.0f) ? (int)floorf(len * litterPerMeter) : 0;
        for (int j = 0; j < litterTarget && count < capacity; ++j) {
            const uint32_t k = (baseSeed + 0x9E37u) ^ ((uint32_t)i * 83492791u) ^ ((uint32_t)j * 2654435761u);
            const float u = Debris_Random(k + 13u);
            const float v = Debris_Random(k + 37u);
            const float r = Debris_Random(k + 61u);
            const float sign = (j & 1) ? 1.0f : -1.0f;
            const float across = sign * (hw + (v - 0.35f) * 1.15f);
            const unsigned char type = (r < 0.19f) ? MAP_DEBRIS_TWIG : MAP_DEBRIS_LEAF;
            Color color = {0};
            if (type == MAP_DEBRIS_LEAF && Debris_Random(k + 97u) < 0.27f)
                color = (Color){137, 142, 70, 255};
            outItems[count++] = (MapDebrisPlacement){
                .position = {a.x + dx * u + nx * across, 0.0f, a.y + dz * u + nz * across},
                .rotationDeg = 360.0f * Debris_Random(k + 149u),
                .scale = 0.62f + 0.65f * Debris_Random(k + 173u),
                .color = color,
                .type = type,
            };
        }
    }
    return count;
}