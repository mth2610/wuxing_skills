// Núi Mắt Rồng & Hang Mắt Rồng — Streamed World Zone ("hang_mat_rong")
// Included by maps/worlds/bai_dau/bai_dau.c — north of Bãi Dâu (x = -120..90, z = -300..-120).
// Unifies the Ch01 Ep05 twin hollows / Am Đá trail with the vaulted karst cave chamber.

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
    // The basin rises above the water before the edge of the pond mesh.
    const float rimY = Lerp(40.6f, 43.6f, Smooth(2.4f, 5.2f, de));
    y = Lerp(y, rimY, 1.0f - Smooth(6.5f, 10.5f, de));

    // West hollow (hốc phía tây: half-dry with upside-down tree) at (-34, -195)
    const float dw = hypotf(x + 34.0f, z + 195.0f);
    y = Lerp(y, 40.30f, 1.0f - Smooth(3.5f, 10.5f, dw));

    // Walkable flat cavern floor at Hang Mắt Rồng (-20, -184..-170)
    const float caveAlong = Smooth(-193.0f, -187.5f, z) * (1.0f - Smooth(-170.0f, -160.0f, z));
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
    // Sống đá (rocky spine) separating the two hollows + drainage channel + upside-down tree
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
    for (int b = 0; b < 5; ++b) {
        const float ang = 2.0f * PI * (float)b / 5.0f;
        const Vector3 top = {west.x, west.y + 3.2f, west.z};
        const Vector3 tip = {west.x + cosf(ang) * 1.65f, west.y + 4.35f, west.z + sinf(ang) * 1.65f};
        Post(top, tip, 0.14f, 0.05f, deadWood);
    }
}

static void DrawMatRongCaveVault(void)
{
    // Hang Mắt Rồng — walkable double-walled limestone karst vault at (-20, -184..-170)
    const Texture2D stoneTex = VillageBake_IsShadow() ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const Color tint = s_lighting.current.propTint;
    const float floorY = 42.40f;
    const float cx = -20.0f;
    const float zStart = -185.0f;
    const float zEnd = -171.0f;

    const int lenSegs = 8;
    const int arcSegs = 10;
    Vector3 inRing[9][11];
    Vector3 outRing[9][11];

    for (int i = 0; i <= lenSegs; ++i) {
        const float u = (float)i / (float)lenSegs;
        const float z = Lerp(zStart, zEnd, u);
        const float mouthFlare = 1.0f + 0.15f * (2.0f * u - 1.0f) * (2.0f * u - 1.0f);
        const float domeLift   = 1.0f + 0.14f * sinf(u * PI);
        for (int j = 0; j <= arcSegs; ++j) {
            const float v = (float)j / (float)arcSegs;
            const float theta = v * PI;
            const float nIn  = 0.35f * sinf(z * 0.45f + theta * 3.0f) + 0.20f * cosf(z * 0.72f - theta * 5.0f);
            const float nOut = 0.85f * sinf(z * 0.28f + theta * 2.5f) + 0.45f * cosf(z * 0.52f + theta * 4.0f);

            const float inRx = 3.4f * mouthFlare + nIn * 0.45f;
            const float inRy = 6.2f * domeLift   + nIn * 0.50f;
            inRing[i][j] = (Vector3){cx + cosf(theta) * inRx, floorY - 0.5f + sinf(theta) * inRy, z};

            const float outRx = (7.2f + nOut) * (0.88f + 0.12f * sinf(u * PI));
            const float outRy = fmaxf(inRy + 2.3f, (9.2f + nOut) * (0.86f + 0.14f * sinf(u * PI)));
            outRing[i][j] = (Vector3){cx + cosf(theta) * outRx, floorY - 1.8f + sinf(theta) * outRy, z};
        }
    }

    for (int i = 0; i < lenSegs; ++i) {
        const float u0 = (float)i / (float)lenSegs;
        const float u1 = (float)(i + 1) / (float)lenSegs;
        const float shade0 = 0.54f + 0.46f * fabsf(2.0f * u0 - 1.0f);
        const float shade1 = 0.54f + 0.46f * fabsf(2.0f * u1 - 1.0f);
        for (int j = 0; j < arcSegs; ++j) {
            const float v0 = (float)j / (float)arcSegs;
            const float v1 = (float)(j + 1) / (float)arcSegs;

            const Vector3 ia = inRing[i][j], ib = inRing[i + 1][j], ic = inRing[i + 1][j + 1], id = inRing[i][j + 1];
            const Vector3 nIn = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(ib, ia), Vector3Subtract(id, ia)));
            const Color cIn0 = VillageKit_FaceTint(ColorTint((Color){(unsigned char)(144 * shade0), (unsigned char)(146 * shade0), (unsigned char)(136 * shade0), 255}, tint), nIn);
            const Color cIn1 = VillageKit_FaceTint(ColorTint((Color){(unsigned char)(144 * shade1), (unsigned char)(146 * shade1), (unsigned char)(136 * shade1), 255}, tint), nIn);
            VillageBake_EmitQuad(stoneTex, false,
                                 ia, (Vector2){u0 * 5.0f, v0 * 4.0f}, cIn0,
                                 ib, (Vector2){u1 * 5.0f, v0 * 4.0f}, cIn1,
                                 ic, (Vector2){u1 * 5.0f, v1 * 4.0f}, cIn1,
                                 id, (Vector2){u0 * 5.0f, v1 * 4.0f}, cIn0);

            const Vector3 oa = outRing[i][j], ob = outRing[i + 1][j], oc = outRing[i + 1][j + 1], od = outRing[i][j + 1];
            const Vector3 nOut = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(od, oa), Vector3Subtract(ob, oa)));
            const Color baseOut = (nOut.y > 0.55f) ? (Color){82, 108, 66, 255} : (Color){132, 134, 124, 255};
            const Color cOut = VillageKit_FaceTint(ColorTint(baseOut, tint), nOut);
            VillageBake_EmitQuad(stoneTex, false,
                                 oa, (Vector2){u0 * 6.0f, v0 * 4.0f}, cOut,
                                 od, (Vector2){u0 * 6.0f, v1 * 4.0f}, cOut,
                                 oc, (Vector2){u1 * 6.0f, v1 * 4.0f}, cOut,
                                 ob, (Vector2){u1 * 6.0f, v0 * 4.0f}, cOut);
        }
    }

    // Close both cave-mouth stone rims
    for (int end = 0; end < 2; ++end) {
        const int idx = (end == 0) ? 0 : lenSegs;
        const Vector3 nEnd = (end == 0) ? (Vector3){0.0f, 0.0f, -1.0f} : (Vector3){0.0f, 0.0f, 1.0f};
        const Color cRim = VillageKit_FaceTint(ColorTint((Color){126, 128, 118, 255}, tint), nEnd);
        for (int j = 0; j < arcSegs; ++j) {
            const Vector3 a = inRing[idx][j], b = inRing[idx][j + 1];
            const Vector3 c = outRing[idx][j + 1], d = outRing[idx][j];
            if (end == 1) {
                VillageBake_EmitQuad(stoneTex, false, a, (Vector2){0,0}, cRim, d, (Vector2){0,1}, cRim, c, (Vector2){1,1}, cRim, b, (Vector2){1,0}, cRim);
            } else {
                VillageBake_EmitQuad(stoneTex, false, a, (Vector2){0,0}, cRim, b, (Vector2){1,0}, cRim, c, (Vector2){1,1}, cRim, d, (Vector2){0,1}, cRim);
            }
        }
    }

    // Hanging limestone stalactites (nhũ đá) + stone altar + cave lanterns
    const Color stalCol = ColorTint((Color){154, 150, 134, 255}, tint);
    for (int k = 0; k < 14; ++k) {
        const uint32_t s = 9101u + (uint32_t)k * 37u;
        // Embed each root in a real vault facet so it follows the irregular dome.
        const int row = 1 + (int)(s % (lenSegs - 2));
        const int col = 3 + (int)((s / 7u) % 4u);
        const Vector3 root = Vector3Lerp(inRing[row][col], inRing[row + 1][col + 1], 0.5f);
        const float len = 0.8f + 1.5f * UnitHash(s + 23u);
        VillageBake_EmitCylinderEx((Vector3){root.x, root.y + 0.28f, root.z},
                                   (Vector3){root.x, root.y - len, root.z},
                                   0.18f + 0.16f * UnitHash(s + 31u), 0.03f, 6, stalCol);
    }
    VillageKit_DrawAncientPaving((Vector3){cx, floorY + 0.04f, 0.5f * (zStart + zEnd)}, 0.0f, 5.2f, 15.0f, VK_PAVING_DINH_FLAGSTONE, 921u);
    VillageKit_DrawStoneLantern((Vector3){cx - 2.3f, floorY, zEnd - 1.2f});
    VillageKit_DrawStoneLantern((Vector3){cx + 2.3f, floorY, zStart + 1.2f});
}

static void DrawMatRongAmDa(void)
{
    // Am Đá Mắt Rồng (mái đá tự nhiên & chỗ ở cũ của Lê Mộc) at (-20, -222)
    const Vector3 am = Grounded(-20.0f, -222.0f);
    const Color darkStone = {84, 86, 80, 255};
    FinishBox(TEX_STONE, am.x, am.y, am.z - 2.2f, 5.4f, 2.6f, 1.4f, darkStone, kStone);
    FinishBox(TEX_STONE, am.x - 2.4f, am.y, am.z, 0.9f, 2.5f, 3.8f, darkStone, kStone);
    FinishBox(TEX_STONE, am.x + 2.4f, am.y, am.z, 0.9f, 2.5f, 3.8f, darkStone, kStone);
    FinishBox(TEX_STONE, am.x, am.y + 2.45f, am.z - 0.3f, 6.2f, 0.75f, 4.8f, (Color){76, 78, 72, 255}, kStone);
    Post((Vector3){am.x + 1.4f, am.y, am.z + 1.1f}, (Vector3){am.x + 1.4f, am.y + 2.2f, am.z + 1.1f}, 0.06f, 0.055f, kBamboo);
    VillageKit_DrawWaterJar((Vector3){am.x - 1.3f, am.y, am.z - 0.6f}, 0.36f);
    VillageBake_EmitCylinder((Vector3){am.x + 0.3f, am.y, am.z + 0.2f}, 0.26f, 0.26f, 0.34f, 8, PhaseColor(kWood));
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
    {{{-29, 38, -187}, {-11, 56, -169}}, DrawMatRongGroupCb, NULL, (void *)(intptr_t)1, {0,0,0,0}},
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

static void MatRong_CreateRocks(void)
{
    s_matRongRocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                              "assets/textures/rock_normal.png",
                                              "assets/textures/rock_roughness.png", 80);
    for (int i = 0; i < 72; ++i) {
        const uint32_t s = 6101u + (uint32_t)i * 47u;
        const float x = Lerp(-98.0f, 65.0f, UnitHash(s));
        const float z = Lerp(-272.0f, -126.0f, UnitHash(s + 11u));
        // Keep cave floor, Am Đá, East Hollow pool, and approach trail clear
        if (fabsf(x + 23.5f) < 4.0f && z > -220.0f && z < -183.0f) continue;
        if (fabsf(x + 20.0f) < 7.5f && z > -190.0f && z < -166.0f) continue;
        if (hypotf(x + 20.0f, z + 222.0f) < 7.5f) continue;
        if (hypotf(x + 6.0f, z + 195.0f) < 8.0f) continue;
        if (PointSegmentDistance((Vector2){x, z}, (Vector2){-48.0f, -92.0f}, (Vector2){-40.0f, -145.0f}) < 5.0f ||
            PointSegmentDistance((Vector2){x, z}, (Vector2){-40.0f, -145.0f}, (Vector2){-20.0f, -180.0f}) < 5.0f)
            continue;
        Vector3 p, n;
        SampleGroundSurfaceLamKinhMap(x, z, &p, &n);
        p.y -= 0.25f;
        const float r = 1.1f + 2.4f * UnitHash(s + 23u);
        const float h = r * (0.55f + 0.35f * UnitHash(s + 31u));
        MapProp_AddRockItem(&s_matRongRocks, p, r, h, 360.0f * UnitHash(s + 41u),
                            (i % 3 == 0) ? MAP_ROCK_GRANITE : MAP_ROCK_BOULDER);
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
    MapProp_AddSolidCollider(&s_matRongSolids, -25.2f, -178.0f, 1.8f, 7.5f, 50.0f, false); // Cave west flank
    MapProp_AddSolidCollider(&s_matRongSolids, -14.8f, -178.0f, 1.8f, 7.5f, 50.0f, false); // Cave east flank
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
        MapProp_PrepareWaterSurface(&s_matRongEastWater);
    }
}

static void MatRong_PrepareZone(Camera3D camera, const MapLightingController *lighting, void *user)
{
    (void)camera;
    (void)user;
    if (!s_region.heights || s_anyArchLoaded || s_villageStatic.shader.id == 0) return;
    VillageScene_Sync(&s_matRongScene, lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    s_villageCaster = (Shader){0};
}

static void MatRong_DrawOpaqueZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    VillageScene_DrawOpaque(&s_matRongScene, eye, s_villageStatic, surfaceState, s_villageDebug, useBaked);
    MapProp_DrawRockSystem(&s_matRongRocks, false);
    if (s_matRongEastWater.ready) MapProp_DrawWaterBed(&s_matRongEastWater, s_time);
    SyncVillageKitContext(false);
    s_villageReceivesShadow = true;
    VillageScene_DrawOverlayAndDynamic(&s_matRongScene, s_villageStatic, s_villageBatch,
                                       surfaceState, s_villageDebug, useBaked);
    s_villageReceivesShadow = false;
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
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    VillageScene_DrawShadowCasters(&s_matRongScene, depth, staticPass, lightVP, useBaked);
    MapProp_DrawRockSystemShadowCasters(&s_matRongRocks, depth);
}

static void MatRong_ResolveCollisionZone(Vector3 *pos, float agentRadius, float stepHeight,
                                         float *inOutGroundY, void *user)
{
    (void)user;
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
    // Ultra-low-poly karst arch & crest silhouette visible from 0.45..4.0 km away
    const Color karstCol = PhaseColor((Color){114, 118, 108, 255});
    const Color mossCol  = PhaseColor((Color){84, 106, 68, 255});
    VillageBake_EmitCube((Vector3){-20.0f, 47.0f, -178.0f}, 14.0f, 9.0f, 16.0f, karstCol);
    VillageBake_EmitCube((Vector3){-20.0f, 52.0f, -178.0f}, 12.0f, 3.0f, 14.0f, mossCol);
    VillageBake_EmitCube((Vector3){-20.0f, 45.2f, -222.0f}, 6.5f, 3.6f, 5.0f, karstCol);
}

static const VillageSceneGroup kMatRongProxyGroups[1] = {
    {{{-45.0f, 36.0f, -230.0f}, {5.0f, 58.0f, -165.0f}}, DrawMatRongProxySilhouette, NULL, NULL, {0,0,0,0}},
};

static void MatRong_DrawProxyZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights || s_villageStatic.shader.id == 0) return;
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
