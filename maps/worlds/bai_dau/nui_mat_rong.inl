// Núi Mắt Rồng & Hang Mắt Rồng — Streamed World Zone ("hang_mat_rong")
// Included by maps/worlds/bai_dau/bai_dau.c — north of Bãi Dâu (x = -120..90, z = -300..-120).
// Unifies the Ch01 Ep05 twin hollows / Am Đá trail with the vaulted karst cave chamber.

#include "maps/toolkit/map_karst.h"

// Story-scale passage between the existing trail and the twin hollows.
static const MapKarst kMatRongCave = {{-20,42.4f,-178.5f},{0,-1},16,9.5f,8.3f};

#define MAT_RONG_RIDGE_Y       44.0f
#define MAT_RONG_EAST_WATER_Y  42.65f
#define MAT_RONG_MAX_SOLIDS    32

static VillageScene s_matRongScene;
static VillageScene s_matRongProxyScene;
static bool s_matRongProxyInit = false;
static MapWaterSurface s_matRongEastWater;
static MapRockSystem s_matRongRocks;
static MapRegionPatch s_matRongPatch;
static MapSolidCollider s_matRongSolidItems[MAT_RONG_MAX_SOLIDS];
static MapSolidColliderSet s_matRongSolids = {s_matRongSolidItems, 0, MAT_RONG_MAX_SOLIDS};
static bool s_matRongLoaded = false;

static float MatRong_ShapeHeight(float x, float z, float demY, void *user)
{
    (void)user;
    if (x < -120.0f || x > 90.0f || z > -120.0f || z < -300.0f) return demY;

    // Outer 22m feather ring so the zone blends with C1 continuity into the 30m DEM
    const float edgeMask =
        Smooth(-120.0f, -98.0f, x) * (1.0f - Smooth(68.0f, 90.0f, x)) *
        Smooth(-300.0f, -278.0f, z) * (1.0f - Smooth(-142.0f, -120.0f, z));
    if (edgeMask <= 0.0f) return demY;

    // Main mountain mass centered at (-20, -198) rising from Bãi Dâu's north edge:
    // sculpted with asymmetric limestone ribs, eroded rain-gully channels, and karst ledges
    // so the south face reads as real geological strata instead of a smooth radial cone.
    const float dx = (x + 20.0f) / 72.0f;
    const float dz = (z + 198.0f) / 68.0f;
    const float mass = 1.0f - Smooth(0.18f, 1.05f, sqrtf(dx * dx + dz * dz));
    float y = fmaxf(demY, Lerp(demY, MAT_RONG_RIDGE_Y, mass));
    const float flankMask = Smooth(0.08f, 0.45f, mass) * (1.0f - Smooth(0.86f, 0.99f, mass));
    if (flankMask > 0.001f) {
        const float rA = 1.0f - fabsf(sinf((x + 22.0f) * 0.075f + (z + 188.0f) * 0.048f + 0.65f * cosf((z + 196.0f) * 0.062f)));
        const float rB = 1.0f - fabsf(sinf((x - 4.0f) * 0.092f - (z + 178.0f) * 0.064f + 0.95f));
        const float rC = 1.0f - fabsf(sinf((x + 36.0f) * 0.058f - (z + 165.0f) * 0.082f + 1.85f));
        const float spurRibs = (rA * rA * 4.4f + rB * rB * 3.2f + rC * 1.8f);
        const float gullySin = 0.5f + 0.5f * sinf((x + 26.0f) * 0.105f - (z + 174.0f) * 0.055f + 0.70f * sinf((x + 18.0f) * 0.040f));
        const float gullySin2 = 0.5f + 0.5f * cosf((x - 8.0f) * 0.086f + (z + 168.0f) * 0.068f);
        const float erosionGully = -3.4f * gullySin * gullySin - 2.2f * gullySin2 * gullySin2;
        y += flankMask * (spurRibs + erosionGully);
    }

    // Gentle walkable trail ramp from Khe Nước (-48, -92) -> Đầu Trâu (-40, -145) -> Saddle (-20, -178)
    const Vector2 p = {x, z};
    const float d1 = PointSegmentDistance(p, (Vector2){-48.0f, -92.0f}, (Vector2){-40.0f, -145.0f});
    const float d2 = PointSegmentDistance(p, (Vector2){-40.0f, -145.0f}, (Vector2){-20.0f, -180.0f});
    const float trailMask = 1.0f - Smooth(2.2f, 6.5f, fminf(d1, d2));
    const float trailT = Clamp((-92.0f - z) / 88.0f, 0.0f, 1.0f);
    y = Lerp(y, Lerp(12.5f, 43.2f, trailT), trailMask * 0.65f);

    // East hollow (hốc phía đông: clear green water) at (-6, -195)
    const float de = hypotf(x + 6.0f, z + 195.0f);
    // The basin rises above the water before the edge of the pond mesh.
    const float rimY = Lerp(40.6f, 43.6f, Smooth(2.4f, 5.2f, de));
    y = Lerp(y, rimY, 1.0f - Smooth(6.5f, 10.5f, de));

    // West hollow (hốc phía tây: half-dry with upside-down tree) at (-34, -195)
    const float dw = hypotf(x + 34.0f, z + 195.0f);
    y = Lerp(y, 40.30f, 1.0f - Smooth(3.5f, 10.5f, dw));

    // Walkable flat cavern floor at Hang Mắt Rồng (-20, -184..-170)
    const float caveAlong = Smooth(-194.5f, -188.0f, z) * (1.0f - Smooth(-168.0f, -160.0f, z));
    const float cavePerp  = 1.0f - Smooth(5.0f, 10.0f, fabsf(x + 20.0f));
    y = Lerp(y, 42.40f, caveAlong * cavePerp);

    // Am Đá flat shelter pad behind the hollows at (-20, -222)
    const float da = hypotf(x + 20.0f, z + 222.0f);
    y = Lerp(y, 43.50f, 1.0f - Smooth(3.5f, 8.0f, da));

    y = MapZoneData_ApplyHeightStamps(&s_matRongPatchData, x, z, y);
    return Lerp(demY, y, edgeMask);
}

static void DrawMatRongTwinHollows(void)
{
    // Moss-lined old drainage channel (rãnh dẫn nước cũ) from East hollow (-6, -195) southward
    for (int i = 0; i < 5; ++i) {
        const float cx = -6.0f - (float)i * 1.1f;
        const float cz = -185.0f + (float)i * 3.0f;
        const Vector3 p = Grounded(cx, cz);
        FinishBox(TEX_STONE, p.x - 0.85f, p.y, p.z, 0.45f, 0.55f, 2.8f, (Color){88, 96, 82, 255}, kStone);
        FinishBox(TEX_STONE, p.x + 0.85f, p.y, p.z, 0.45f, 0.55f, 2.8f, (Color){88, 96, 82, 255}, kStone);
    }
    // Upside-down leafless tree (cây mọc ngược) in the West hollow (-34, -195)
    const Vector3 west = Grounded(-34.0f, -195.0f);
    const Color deadWood = {64, 52, 44, 255};
    Post((Vector3){west.x, west.y - 0.2f, west.z}, (Vector3){west.x, west.y + 3.4f, west.z}, 0.22f, 0.42f, deadWood);
    for (int b = 0; b < 5; ++b) {
        const float ang = 2.0f * PI * (float)b / 5.0f;
        const Vector3 top = {west.x, west.y + 3.2f, west.z};
        const Vector3 tip = {west.x + cosf(ang) * 1.65f, west.y + 4.35f, west.z + sinf(ang) * 1.65f};
        Post(top, tip, 0.14f, 0.05f, deadWood);
    }
}

static void DrawMatRongCaveVault(void)
{
    MapKarst_Draw(&kMatRongCave,s_lighting.current.propTint,false);
}

static void DrawMatRongAmDa(void)
{
    // Am Đá Mắt Rồng (mái đá tự nhiên & chỗ ở cũ của Lê Mộc) at (-20, -222)
    const Vector3 am = Grounded(-20.0f, -222.0f);
    const Color stone=PhaseColor((Color){173,177,164,255});
    MapKarst_Outcrop((Vector3){am.x,am.y-0.6f,am.z-2.2f},(Vector3){5.4f,3.6f,1.6f},2,stone);
    for (int side=-1; side<=1; side+=2) {
        for (int i=0; i<3; ++i) {
            const Vector3 p={am.x+2.42f*side,am.y-0.6f,am.z-1.26f+1.24f*i};
            MapKarst_Outcrop(p,(Vector3){1.12f,3.5f-0.1f*i,1.92f},3*i+side,stone);
        }
    }
    MapKarst_Outcrop((Vector3){am.x,am.y+2.34f,am.z-0.3f},(Vector3){6.8f,1.46f,5.6f},3,stone);
    MapKarst_Outcrop((Vector3){am.x-0.2f,am.y+3.32f,am.z-0.8f},(Vector3){5.8f,0.94f,4.2f},5,stone);
    Post((Vector3){am.x + 1.4f, am.y, am.z + 1.1f}, (Vector3){am.x + 1.4f, am.y + 2.2f, am.z + 1.1f}, 0.06f, 0.055f, kBamboo);
    VillageKit_DrawWaterJar((Vector3){am.x - 1.3f, am.y, am.z - 0.6f}, 0.36f);
    VillageBake_EmitCylinder((Vector3){am.x + 0.3f, am.y, am.z + 0.2f}, 0.26f, 0.26f, 0.34f, 8, PhaseColor(kWood));
}

static void DrawMatRongTrailMarker(void)
{
    // Tảng đá đầu trâu (mid-slope buffalo-head boulder) at (-40, -145)
    const Vector3 rock = Grounded(-40.0f, -145.0f);
    const Color stone=PhaseColor((Color){166,174,151,255});
    MapKarst_Outcrop((Vector3){rock.x,rock.y-0.9f,rock.z},(Vector3){3.5f,3.4f,3.4f},1,stone);
    MapKarst_Outcrop((Vector3){rock.x+1.15f,rock.y-0.7f,rock.z+0.45f},(Vector3){1.8f,2.2f,2},4,stone);
    VillageKit_DrawStoneLantern((Vector3){rock.x - 2.0f, rock.y, rock.z + 1.2f});
}

static void DrawMatRongGroupCb(void *idxPtr);

static const VillageSceneGroup kMatRongGroups[] = {
    {{{-48, 36, -210}, {8, 54, -178}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)0, {0,0,0,0}},
    {{{-31, 37, -190}, {-9, 62, -167}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)1, {0,0,0,0}},
    {{{-26, 40, -230}, {-14, 52, -215}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)2, {0,0,0,0}},
    {{{-45, 22, -152}, {-35, 34, -138}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)3, {0,0,0,0}},
    {{{-120,-8,-300},{90,128,-120}}, DrawZonePropsCb, NULL, &s_matRongPatchData, {0,0,0,0}},
};

enum { MAT_RONG_GROUP_COUNT = (int)(sizeof(kMatRongGroups) / sizeof(kMatRongGroups[0])) };

static void DrawMatRongGroupCb(void *idxPtr)
{
    static void (*const kFns[MAT_RONG_GROUP_COUNT])(void) = {
        DrawMatRongTwinHollows, DrawMatRongCaveVault, DrawMatRongAmDa, DrawMatRongTrailMarker,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < MAT_RONG_GROUP_COUNT && kFns[idx]) kFns[idx]();
}

static bool MatRong_AllowRockSite(float x, float z, float r, void *ctx)
{
    (void)ctx;
    const float pad = r + 1.2f;
    if (fabsf(x + 23.5f) < 4.0f + pad && z > -220.0f && z < -183.0f) return false;
    if (fabsf(x + 20.0f) < 7.5f + pad && z > -190.0f && z < -166.0f) return false;
    if (hypotf(x + 20.0f, z + 222.0f) < 7.5f + pad) return false;
    if (hypotf(x + 6.0f, z + 195.0f) < 8.0f + pad) return false;
    if (PointSegmentDistance((Vector2){x, z}, (Vector2){-48.0f, -92.0f}, (Vector2){-40.0f, -145.0f}) < 5.0f + pad ||
        PointSegmentDistance((Vector2){x, z}, (Vector2){-40.0f, -145.0f}, (Vector2){-20.0f, -180.0f}) < 5.0f + pad)
        return false;
    return true;
}

static void MatRong_CreateRocks(void)
{
    s_matRongRocks = MapProp_CreateRockSystem("assets/textures/rocks/limestone_diffuse.png",
                                              "assets/textures/rocks/limestone_normal.png",
                                              "assets/textures/rocks/limestone_roughness.png", 96);
    // The broken stone divide follows the solid between the hollows.
    for (int i=0; i<8; ++i) {
        Vector3 p = Grounded(-20.0f+0.24f*sinf(3.8f*i), -200.7f+1.63f*i);
        MapProp_AddGroundedRock(&s_matRongRocks,p,1.15f,0.88f+0.82f*UnitHash(i+18u),
                            360*UnitHash(i+61u),i%3 ? MAP_ROCK_LIMESTONE : MAP_ROCK_SLATE, LamKinhTerrainHeightCb, NULL);
    }
    // Anchor multi-rock karst outcrop clusters onto convex mountain spurs, summit shoulders,
    // and foot-ledges instead of sprinkling isolated round pebbles on smooth open slopes.
    static const Vector3 kKarstClusters[] = {
        // (x, z, anchorRadius) — convex rocky ribs & summit buttresses around Núi Mắt Rồng
        {-36.0f, -184.0f, 3.2f}, {-5.0f, -176.0f, 3.0f}, {-48.0f, -162.0f, 3.4f},
        { 14.0f, -168.0f, 3.1f}, {-28.0f, -152.0f, 2.8f}, {  4.0f, -150.0f, 2.9f},
        {-62.0f, -174.0f, 3.5f}, { 28.0f, -182.0f, 3.3f}, {-12.0f, -138.0f, 2.7f},
        {-54.0f, -136.0f, 2.9f}, { 22.0f, -148.0f, 2.6f}, {-32.0f, -214.0f, 3.2f},
        {  8.0f, -218.0f, 3.0f}, {-64.0f, -206.0f, 3.4f},
    };
    for (size_t i = 0; i < sizeof(kKarstClusters) / sizeof(kKarstClusters[0]); ++i) {
        const uint32_t s = 6101u + (uint32_t)i * 73u;
        const float x = kKarstClusters[i].x, z = kKarstClusters[i].y, r = kKarstClusters[i].z;
        if (!MatRong_AllowRockSite(x, z, r, NULL)) continue;
        Vector3 p, n;
        SampleGroundSurfaceLamKinhMap(x, z, &p, &n);
        MapRockItem anchor = {
            .position = p,
            .radiusScale = r,
            .heightScale = r * (0.46f + 0.24f * UnitHash(s + 13u)),
            .rotationDeg = 360.0f * UnitHash(s + 29u),
            .archetype = (i % 2 == 0) ? MAP_ROCK_LIMESTONE : MAP_ROCK_SLATE,
        };
        MapProp_AddGroundedRockCluster(&s_matRongRocks, anchor, 5, r * 2.5f, s,
                                       LamKinhTerrainHeightCb, MatRong_AllowRockSite, NULL);
    }
}

static bool MatRong_IsFoliageExcluded(float x, float z, void *user)
{
    (void)user;
    if (fabsf(x + 23.5f) < 1.5f && z > -219.0f && z < -185.0f) return true;
    if (fabsf(x + 20.0f) < 6.0f && z > -188.0f && z < -168.0f) return true; // Cave interior
    if (hypotf(x + 6.0f, z + 195.0f) < 6.4f) return true;                   // East Hollow pool
    if (hypotf(x + 20.0f, z + 222.0f) < 4.5f) return true;                  // Am Đá shelter
    if (PointSegmentDistance((Vector2){x, z}, (Vector2){-48.0f, -92.0f}, (Vector2){-40.0f, -145.0f}) < 2.2f ||
        PointSegmentDistance((Vector2){x, z}, (Vector2){-40.0f, -145.0f}, (Vector2){-20.0f, -180.0f}) < 2.2f)
        return true;
    return MapZoneData_IsFoliageExcluded(&s_matRongPatchData, x, z);
}

static bool MatRong_LoadZone(void *user)
{
    (void)user;
    if (s_matRongLoaded) return true;
    VillageScene_Init(&s_matRongScene, kMatRongGroups, MAT_RONG_GROUP_COUNT - (s_matRongPatchData.propCount == 0));
    s_matRongScene.coldBakeBudget = 2;
    if (s_region.heights) {
        MapProp_BuildRegionPatchMesh(&s_matRongPatch, false, 30.0f, CreatePatchGroundMeshCb, &s_matRongPatch);
        s_matRongEastWater = MapProp_CreateWaterSurface(
            MapProp_DefaultPondWaterConfig((Vector3){-6.0f, MAT_RONG_EAST_WATER_Y, -195.0f}, 5.8f, 5.8f, 40.6f, 8701u));
        if (s_matRongEastWater.ready) {
            MapProp_UpdateWaterSurface(&s_matRongEastWater, 0.016f);
            MapProp_PrepareWaterSurface(&s_matRongEastWater);
        }
        MatRong_CreateRocks();
    }
    s_matRongSolids.count = 0;
    MapProp_AddSolidCollider(&s_matRongSolids, -20.0f, -195.0f, 1.4f, 6.5f, 46.5f, false);
    MapProp_AddSolidCollider(&s_matRongSolids, -34.0f, -195.0f, 0.55f, 0.55f, 45.0f, true);
    // The three walls surround an open shelter. The quest marker is inside it.
    MapProp_AddSolidCollider(&s_matRongSolids, -20, -224.2f, 2.7f, 0.7f, 46.1f, false);
    MapProp_AddSolidCollider(&s_matRongSolids, -22.4f, -222, 0.45f, 1.9f, 46.0f, false);
    MapProp_AddSolidCollider(&s_matRongSolids, -17.6f, -222, 0.45f, 1.9f, 46.0f, false);
    MapProp_AddSolidCollider(&s_matRongSolids, -40.0f, -145.0f, 1.8f, 1.8f, Grounded(-40.0f, -145.0f).y + 2.4f, true);
    MapZoneData_AddColliders(&s_matRongPatchData, &s_matRongSolids);
    s_matRongLoaded = true;
    return true;
}

static void MatRong_UnloadZone(void *user)
{
    (void)user;
    VillageScene_Unload(&s_matRongScene);
    MapProp_UnloadWaterSurface(&s_matRongEastWater);
    MapProp_UnloadRockSystem(&s_matRongRocks);
    s_matRongSolids.count = 0;
    s_matRongLoaded = false;
}

static void MatRong_UpdateZone(float dt, Vector3 focus, void *user)
{
    (void)focus;
    (void)user;
    if (s_matRongEastWater.ready) {
        MapProp_UpdateWaterSurface(&s_matRongEastWater, dt);
        if (!(MapManager_GetDevHiddenLayers() & MAP_DEV_LAYER_WATER))
            MapProp_PrepareWaterSurface(&s_matRongEastWater);
    }
}

static void MatRong_PrepareZone(Camera3D camera, const MapLightingController *lighting, void *user)
{
    (void)camera;
    (void)user;
    if (!s_region.heights || s_anyArchLoaded || s_villageStatic.shader.id == 0) return;
    if (MapManager_GetDevHiddenLayers() & MAP_DEV_LAYER_BUILDINGS) return;
    VillageScene_Sync(&s_matRongScene, lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    s_villageCaster = (Shader){0};
}

static void MatRong_DrawOpaqueZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS))
        VillageScene_DrawOpaque(&s_matRongScene, eye, s_villageStatic, surfaceState, s_villageDebug, useBaked);
    if (!(hidden & MAP_DEV_LAYER_ROCKS)) MapProp_DrawRockSystem(&s_matRongRocks, false);
    if (!(hidden & MAP_DEV_LAYER_WATER) && s_matRongEastWater.ready)
        MapProp_DrawWaterBed(&s_matRongEastWater, s_time);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS)) {
        SyncVillageKitContext(false);
        s_villageReceivesShadow = true;
        VillageScene_DrawOverlayAndDynamic(&s_matRongScene, s_villageStatic, s_villageBatch,
                                           surfaceState, s_villageDebug, useBaked);
        s_villageReceivesShadow = false;
    }
}

static void MatRong_DrawTransparentZone(Vector3 eye, void *user)
{
    (void)eye;
    (void)user;
    if (!s_region.heights) return;
    if (s_matRongEastWater.ready) MapProp_DrawWaterOverlay(&s_matRongEastWater, s_time);
}

static void MatRong_DrawCastersZone(Shader depth, bool staticPass, Matrix lightVP, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS))
        VillageScene_DrawShadowCasters(&s_matRongScene, depth, staticPass, lightVP, useBaked);
    if (!(hidden & MAP_DEV_LAYER_ROCKS)) MapProp_DrawRockSystemShadowCasters(&s_matRongRocks, depth);
}

static void MatRong_ResolveCollisionZone(Vector3 *pos, float agentRadius, float stepHeight,
                                         float *inOutGroundY, void *user)
{
    (void)user;
    MapKarst_Resolve(&kMatRongCave,pos,agentRadius);
    MapProp_ResolveSolidCollisions(&s_matRongSolids, pos, agentRadius, stepHeight, inOutGroundY,
                                   LamKinhGroundHeightCb, NULL);
}

static bool MatRong_GetWaterInfoZone(float x, float z, float *outSurfaceY, float *outWaterDepth, void *user)
{
    (void)user;
    if (!s_region.heights) return false;
    const float d = hypotf(x + 6.0f, z + 195.0f);
    if (d <= 5.8f) {
        const float depth = MAT_RONG_EAST_WATER_Y - LamKinhTerrainHeightCb(x, z, NULL);
        if (depth <= 0.0f) return false;
        if (outSurfaceY) *outSurfaceY = MAT_RONG_EAST_WATER_Y;
        if (outWaterDepth) *outWaterDepth = depth;
        return true;
    }
    return false;
}

static void DrawMatRongProxySilhouette(void *user)
{
    (void)user;
    const Color karstCol = PhaseColor((Color){114, 118, 108, 255});
    MapKarst_Draw(&kMatRongCave,s_lighting.current.propTint,true);
    VillageBake_EmitCube((Vector3){-20.0f, 45.2f, -222.0f}, 6.5f, 3.6f, 5.0f, karstCol);
}

static const VillageSceneGroup kMatRongProxyGroups[1] = {
    {{{-45.0f, 36.0f, -230.0f}, {5.0f, 62.0f, -165.0f}}, DrawMatRongProxySilhouette, NULL, NULL, {0,0,0,0}},
};

static void MatRong_DrawProxyZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights || s_villageStatic.shader.id == 0) return;
    if (MapManager_GetDevHiddenLayers() & MAP_DEV_LAYER_BUILDINGS) return;
    if (!s_matRongProxyInit) {
        VillageScene_Init(&s_matRongProxyScene, kMatRongProxyGroups, 1);
        s_matRongProxyInit = true;
    }
    VillageScene_Sync(&s_matRongProxyScene, &s_lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    s_villageCaster = (Shader){0};
    VillageScene_DrawOpaque(&s_matRongProxyScene, eye, s_villageStatic, surfaceState, s_villageDebug, true);
}

static void MatRong_UnloadProxy(void)
{
    if (s_matRongProxyInit) {
        VillageScene_Unload(&s_matRongProxyScene);
        s_matRongProxyInit = false;
    }
}

static void MatRong_RegisterZone(MapWorldStream *stream)
{
    MapProp_InitRegionPatch(&s_matRongPatch, -120.0f, -300.0f, 90.0f, -120.0f, 2.5f);
    MapWorldStream_RegisterZone(stream, &(MapWorldZoneDesc){
        .id = "hang_mat_rong",
        .minX = -120.0f, .minZ = -300.0f, .maxX = 90.0f, .maxZ = -120.0f,
        .loadRadius = 320.0f,
        .unloadRadius = 420.0f,
        .proxyRadius = 4000.0f,
        .alwaysResident = false,
        .terrainPatch = &s_matRongPatch,
        .vtable = {
            .shapeHeight = MatRong_ShapeHeight,
            .getWaterInfo = MatRong_GetWaterInfoZone,
            .isFoliageExcluded = MatRong_IsFoliageExcluded,
            .load = MatRong_LoadZone,
            .unload = MatRong_UnloadZone,
            .update = MatRong_UpdateZone,
            .prepareFrame = MatRong_PrepareZone,
            .drawOpaque = MatRong_DrawOpaqueZone,
            .drawTransparent = MatRong_DrawTransparentZone,
            .drawCasters = MatRong_DrawCastersZone,
            .resolveCollision = MatRong_ResolveCollisionZone,
            .drawProxy = MatRong_DrawProxyZone,
        },
        .user = NULL,
    });
}
