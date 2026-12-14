// Núi Mắt Rồng (Núi Mắt Thần) — Ch01 Ep05: Đường qua núi Mắt Rồng
// Included by maps/worlds/bai_dau/bai_dau.c — north of Bãi Dâu (z = -100..-245).

#define MAT_RONG_RIDGE_Y 44.0f
#define MAT_RONG_EAST_WATER_Y 42.65f

static VillageScene s_matRongScene;
static MapWaterSurface s_matRongEastWater;

static float MatRong_ShapeHeight(float x, float z, float demY)
{
    if (x < -120.0f || x > 80.0f || z > -95.0f || z < -280.0f) return demY;
    // Main mountain mass centered at (-20, -198) rising from Bãi Dâu's north edge
    const float dx = (x + 20.0f) / 72.0f;
    const float dz = (z + 198.0f) / 68.0f;
    const float mass = 1.0f - Smooth(0.18f, 1.05f, sqrtf(dx * dx + dz * dz));
    float y = fmaxf(demY, Lerp(demY, MAT_RONG_RIDGE_Y, mass));

    // Gentle walkable trail ramp from Khe Nước (-48, -92) -> Đầu Trâu (-40, -145) -> Saddle (-20, -178)
    const Vector2 p = {x, z};
    const float d1 = PointSegmentDistance(p, (Vector2){-48.0f, -92.0f}, (Vector2){-40.0f, -145.0f});
    const float d2 = PointSegmentDistance(p, (Vector2){-40.0f, -145.0f}, (Vector2){-20.0f, -180.0f});
    const float trailMask = 1.0f - Smooth(2.2f, 6.5f, fminf(d1, d2));
    const float trailT = Clamp((-92.0f - z) / 88.0f, 0.0f, 1.0f);
    y = Lerp(y, Lerp(12.5f, 43.2f, trailT), trailMask * 0.65f);

    // East hollow (hốc phía đông: clear green water) at (-6, -195)
    const float de = hypotf(x + 6.0f, z + 195.0f);
    y = Lerp(y, 40.60f, 1.0f - Smooth(3.5f, 10.5f, de));

    // West hollow (hốc phía tây: half-dry with upside-down tree) at (-34, -195)
    const float dw = hypotf(x + 34.0f, z + 195.0f);
    y = Lerp(y, 40.30f, 1.0f - Smooth(3.5f, 10.5f, dw));

    // Am Đá flat shelter pad behind the hollows at (-20, -222)
    const float da = hypotf(x + 20.0f, z + 222.0f);
    y = Lerp(y, 43.50f, 1.0f - Smooth(3.5f, 8.0f, da));

    return y;
}

static bool MatRong_InRange(Vector3 eye)
{
    const float dx = eye.x + 20.0f;
    const float dz = eye.z + 185.0f;
    return dx * dx + dz * dz <= 340.0f * 340.0f;
}

static void DrawMatRongTwinHollows(void)
{
    // Sống đá (rocky spine) separating the two hollows + drainage channel + upside-down tree
    const Vector3 spine = Grounded(-20.0f, -195.0f);
    for (int i = -2; i <= 2; ++i) {
        const float rz = -195.0f + (float)i * 3.2f;
        const Vector3 r = Grounded(-20.0f, rz);
        VillageBake_EmitSphereEx((Vector3){r.x, r.y + 0.6f, r.z}, 1.35f, 6, 7, PhaseColor(kStone));
    }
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
    // Inverted root-like crown at the top
    for (int b = 0; b < 5; ++b) {
        const float ang = 2.0f * PI * (float)b / 5.0f;
        const Vector3 top = {west.x, west.y + 3.2f, west.z};
        const Vector3 tip = {west.x + cosf(ang) * 1.65f, west.y + 4.35f, west.z + sinf(ang) * 1.65f};
        Post(top, tip, 0.14f, 0.05f, deadWood);
    }
    // Hang Mắt Rồng fissure entrance (khe nứt) between the hollows on the south slope
    const Vector3 cave = Grounded(-20.0f, -184.0f);
    FinishBox(TEX_STONE, cave.x - 1.6f, cave.y, cave.z, 1.2f, 2.6f, 2.4f, (Color){78, 80, 74, 255}, kStone);
    FinishBox(TEX_STONE, cave.x + 1.6f, cave.y, cave.z, 1.2f, 2.6f, 2.4f, (Color){78, 80, 74, 255}, kStone);
    FinishBox(TEX_STONE, cave.x, cave.y + 2.4f, cave.z, 4.4f, 0.9f, 2.6f, (Color){72, 74, 68, 255}, kStone);
    (void)spine;
}

static void DrawMatRongAmDa(void)
{
    // Am Đá Mắt Rồng (mái đá tự nhiên & chỗ ở cũ của Lê Mộc) at (-20, -222)
    const Vector3 am = Grounded(-20.0f, -222.0f);
    const Color darkStone = {84, 86, 80, 255};
    // Natural stone overhang slab + rear rock wall
    FinishBox(TEX_STONE, am.x, am.y, am.z - 2.2f, 5.4f, 2.6f, 1.4f, darkStone, kStone);
    FinishBox(TEX_STONE, am.x - 2.4f, am.y, am.z, 0.9f, 2.5f, 3.8f, darkStone, kStone);
    FinishBox(TEX_STONE, am.x + 2.4f, am.y, am.z, 0.9f, 2.5f, 3.8f, darkStone, kStone);
    FinishBox(TEX_STONE, am.x, am.y + 2.45f, am.z - 0.3f, 6.2f, 0.75f, 4.8f, (Color){76, 78, 72, 255}, kStone);
    // Decayed bamboo partition, ceramic jar & hearth stones
    Post((Vector3){am.x + 1.4f, am.y, am.z + 1.1f}, (Vector3){am.x + 1.4f, am.y + 2.2f, am.z + 1.1f}, 0.06f, 0.055f, kBamboo);
    VillageKit_DrawWaterJar((Vector3){am.x - 1.3f, am.y, am.z - 0.6f}, 0.36f);
    VillageBake_EmitCylinder((Vector3){am.x + 0.3f, am.y, am.z + 0.2f}, 0.26f, 0.26f, 0.34f, 8, PhaseColor(kWood)); // broken stool
}

static void DrawMatRongTrailMarker(void)
{
    // Tảng đá đầu trâu (mid-slope buffalo-head boulder) at (-40, -145)
    const Vector3 rock = Grounded(-40.0f, -145.0f);
    VillageBake_EmitSphereEx((Vector3){rock.x, rock.y + 1.0f, rock.z}, 1.75f, 7, 8, PhaseColor(kStone));
    VillageBake_EmitSphereEx((Vector3){rock.x + 1.15f, rock.y + 0.75f, rock.z + 0.45f}, 0.92f, 6, 7, PhaseColor((Color){96, 100, 88, 255}));
    VillageKit_DrawStoneLantern((Vector3){rock.x - 2.0f, rock.y, rock.z + 1.2f});
}

static void DrawMatRongGroupCb(void *idxPtr);

static const VillageSceneGroup kMatRongGroups[] = {
    {{{-48, 36, -210}, {8, 54, -178}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)0, {0,0,0,0}},
    {{{-26, 40, -230}, {-14, 52, -215}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)1, {0,0,0,0}},
    {{{-45, 22, -152}, {-35, 34, -138}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)2, {0,0,0,0}},
};

enum { MAT_RONG_GROUP_COUNT = (int)(sizeof(kMatRongGroups) / sizeof(kMatRongGroups[0])) };

static void DrawMatRongGroupCb(void *idxPtr)
{
    static void (*const kFns[MAT_RONG_GROUP_COUNT])(void) = {
        DrawMatRongTwinHollows, DrawMatRongAmDa, DrawMatRongTrailMarker,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < MAT_RONG_GROUP_COUNT && kFns[idx]) kFns[idx]();
}

static void MatRong_Init(bool hasRegion)
{
    VillageScene_Init(&s_matRongScene, kMatRongGroups, MAT_RONG_GROUP_COUNT);
    if (!hasRegion) return;
    s_matRongEastWater = MapProp_CreateWaterSurface(
        MapProp_DefaultPondWaterConfig((Vector3){-6.0f, MAT_RONG_EAST_WATER_Y, -195.0f}, 5.8f, 5.8f, 40.6f, 8701u));
    AddSolid(-20.0f, -195.0f, 1.4f, 6.5f, 46.5f, false); // Rocky spine between hollows
    AddSolid(-34.0f, -195.0f, 0.55f, 0.55f, 45.0f, true); // Upside-down tree
    AddSolid(-20.0f, -222.0f, 3.0f, 2.2f, 47.0f, false);  // Am Đá overhang
    AddSolid(-40.0f, -145.0f, 1.8f, 1.8f, Grounded(-40.0f, -145.0f).y + 2.4f, true); // Tảng đá đầu trâu
}

static void MatRong_Update(float dt)
{
    if (s_matRongEastWater.ready) {
        MapProp_UpdateWaterSurface(&s_matRongEastWater, dt);
        MapProp_PrepareWaterSurface(&s_matRongEastWater);
    }
}

static void MatRong_SyncAndPrepare(const MapLightingController *lighting, Vector3 eye)
{
    if (s_region.heights && MatRong_InRange(eye)) {
        VillageScene_Sync(&s_matRongScene, lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    }
}

static void MatRong_Draw(Vector3 eye, MapSurfaceShader staticShader, MapSurfaceShader batchShader,
                         const MapSurfaceLightingState *surfaceState, int debugView, bool useBaked)
{
    if (!s_region.heights || !MatRong_InRange(eye)) return;
    VillageScene_DrawOpaque(&s_matRongScene, eye, staticShader, surfaceState, debugView, useBaked);
    SyncVillageKitContext(false);
    s_villageReceivesShadow = true;
    VillageScene_DrawOverlayAndDynamic(&s_matRongScene, staticShader, batchShader, surfaceState, debugView, useBaked);
    s_villageReceivesShadow = false;
}

static void MatRong_DrawTransparent(Vector3 eye)
{
    if (!s_region.heights || !MatRong_InRange(eye)) return;
    if (s_matRongEastWater.ready) MapProp_DrawWaterOverlay(&s_matRongEastWater, s_time);
}

static void MatRong_DrawCasters(Shader depth, bool staticPass, Matrix lightVP, bool useBaked)
{
    if (!s_region.heights) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    if (!MatRong_InRange(eye)) return;
    VillageScene_DrawShadowCasters(&s_matRongScene, depth, staticPass, lightVP, useBaked);
}

static bool MatRong_GetWaterInfo(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    if (!s_region.heights) return false;
    const float d = hypotf(x + 6.0f, z + 195.0f);
    if (d <= 5.5f) {
        if (outSurfaceY) *outSurfaceY = MAT_RONG_EAST_WATER_Y;
        if (outWaterDepth) *outWaterDepth = fmaxf(0.15f, MAT_RONG_EAST_WATER_Y - BlendedHeight(x, z));
        return true;
    }
    return false;
}

static void MatRong_Unload(void)
{
    VillageScene_Unload(&s_matRongScene);
    MapProp_UnloadWaterSurface(&s_matRongEastWater);
}
