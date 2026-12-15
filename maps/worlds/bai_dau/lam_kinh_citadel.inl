// Thành Lam Kinh — Historical & Archaeological South-North Axial Layout + Ch01 Ep06
// Constructed via maps/toolkit/map_imperial_kit.h & map_village_kit.h on Copernicus DEM.
//   +X = East, -X = West, +Z = South (Minh Đường / Sông Ngọc), -Z = North (Tựa Sơn / Núi Dầu)
// Included by maps/worlds/bai_dau/bai_dau.c.

#define LAM_KINH_RIVER_Y    11.40f
#define LAM_KINH_MAX_SOLIDS 48

static VillageScene s_lamKinhScene;
static VillageScene s_lamKinhProxyScene;
static bool s_lamKinhProxyInit = false;
static Model s_lamKinhRiverModel;
static BoundingBox s_lamKinhRiverBounds;
static MapWaterSurface s_lamKinhWestLakeSurf;
static MapWaterSurface s_lamKinhWellSurf;
static MapRockSystem s_lamKinhRocks;
static MapLandmarkTree s_lamKinhGardenBanyan;
static MapRegionPatch s_lamKinhPatch;
static MapSolidCollider s_lamKinhSolidItems[LAM_KINH_MAX_SOLIDS];
static MapSolidColliderSet s_lamKinhSolids = {s_lamKinhSolidItems, 0, LAM_KINH_MAX_SOLIDS};
static bool s_lamKinhLoaded = false;

static float LamKinhRectMask(float x, float z, float x0, float x1, float z0, float z1, float feather)
{
    return Smooth(x0 - feather, x0 + feather, x) * (1.0f - Smooth(x1 - feather, x1 + feather, x)) *
           Smooth(z0 - feather, z0 + feather, z) * (1.0f - Smooth(z1 - feather, z1 + feather, z));
}

// Sông Ngọc crescent bow running E-W across the south front of Lam Kinh (Minh Đường)
static float LamKinhSongNgocCenterZ(float x)
{
    return 228.0f - 4.0f * cosf((x - 2970.0f) * 0.012f);
}

static float LamKinh_ShapeHeight(float x, float z, float demY, void *user)
{
    (void)user;
    if (x < 2760.0f || x > 3150.0f || z < 0.0f || z > 360.0f) return demY;
    // Outer 22m feather ring for seamless C1 blend into the 30m DEM
    const float edgeMask =
        Smooth(2760.0f, 2782.0f, x) * (1.0f - Smooth(3128.0f, 3150.0f, x)) *
        Smooth(0.0f, 22.0f, z) * (1.0f - Smooth(338.0f, 360.0f, z));
    if (edgeMask <= 0.0f) return demY;

    float y = demY;
    // Chợ Ngoài & Ngõ Bác Ninh / Bà Đoan (south of Sông Ngọc)
    y = Lerp(y, 13.4f, LamKinhRectMask(x, z, 2880.0f, 2936.0f, 260.0f, 296.0f, 10.0f));
    // Ngọ Môn, Giếng Cổ & Sân Rồng terrace (north of Sông Ngọc)
    y = Lerp(y, 12.8f, LamKinhRectMask(x, z, 2936.0f, 3010.0f, 144.0f, 206.0f, 8.0f));
    // Chính Điện Lam Kinh (chữ Công) terrace
    y = Lerp(y, 13.6f, LamKinhRectMask(x, z, 2934.0f, 3006.0f, 84.0f, 144.0f, 8.0f));
    // Thái Miếu (Cửu Miếu) rear arc terrace at foot of Núi Dầu
    y = Lerp(y, 14.6f, LamKinhRectMask(x, z, 2908.0f, 3032.0f, 34.0f, 84.0f, 10.0f));
    // Vĩnh Lăng western hill terrace
    y = Lerp(y, 16.2f, LamKinhRectMask(x, z, 2844.0f, 2886.0f, 136.0f, 182.0f, 10.0f));
    // Sân Tập Phường Thợ & Bãi Gỗ (east of Cầu Bạch)
    y = Lerp(y, 12.6f, LamKinhRectMask(x, z, 3022.0f, 3064.0f, 248.0f, 284.0f, 9.0f));
    // Sông Ngọc channel (now carved at crisp 2.5m patch resolution!)
    const float riverX = Smooth(2840.0f, 2862.0f, x) * (1.0f - Smooth(3078.0f, 3100.0f, x));
    const float riverDist = fabsf(z - LamKinhSongNgocCenterZ(x));
    y = Lerp(y, 9.10f, (1.0f - Smooth(11.0f, 21.0f, riverDist)) * riverX);
    // Hồ Tây (western lake feeding Sông Ngọc)
    y = Lerp(y, 9.20f, LamKinhRectMask(x, z, 2848.0f, 2904.0f, 202.0f, 246.0f, 10.0f));
    y = MapZoneData_ApplyHeightStamps(&s_lamKinhPatchData, x, z, y);
    return Lerp(demY, y, edgeMask);
}

static void DrawLamKinhWoodBridge(void)
{
    // Cầu Gỗ & biển Lam Sơn lộ (Ep 6 Sec 0)
    const Vector3 g = Grounded(2835.0f, 250.0f);
    VillageKit_DrawFootbridge((Vector3){g.x - 5.5f, g.y, g.z - 5.5f},
                              (Vector3){g.x + 5.5f, g.y, g.z + 5.5f}, 3.8f, 0.45f);
    Post((Vector3){g.x - 4.2f, g.y, g.z - 2.2f}, (Vector3){g.x - 4.2f, g.y + 2.35f, g.z - 2.2f}, 0.08f, 0.07f, kWood);
    FinishBox(TEX_PLANK, g.x - 4.2f, g.y + 1.85f, g.z - 2.2f, 0.95f, 0.42f, 0.10f, (Color){168, 132, 86, 255}, kWoodCut);
    VillageKit_DrawMarketStall((Vector3){g.x - 7.5f, g.y, g.z + 2.8f}, 45.0f, 401u);
    VillageKit_DrawStoneLantern((Vector3){g.x + 5.8f, g.y, g.z + 2.4f});
}

static void DrawLamKinhOuterMarket(void)
{
    // Chợ Ngoài, Nhà Trọ Bà Đoan, Tiệm Đồ Cổ Bác Ninh, Xưởng Nhạc Cụ Bác Thuyên (Ep 6 Sec 0-2)
    const float y = 13.4f;
    VillageKit_DrawAncientPaving((Vector3){2905.0f, y, 276.0f}, 0.0f, 38.0f, 8.5f, VK_PAVING_COURTYARD_BRICK, 501u);
    VillageKit_DrawMarketStall((Vector3){2886.0f, y, 270.0f}, 180.0f, 503u);
    VillageKit_DrawMarketStall((Vector3){2892.0f, y, 282.5f}, 0.0f, 507u);
    VillageKit_DrawMarketStall((Vector3){2925.0f, y, 282.5f}, 0.0f, 511u);

    const VillageHouseSpec inn = {
        .origin = {2892.0f, y, 265.0f}, .yawDeg = 0.0f,
        .width = 9.2f, .depth = 5.6f, .wallHeight = 2.45f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasKitchenAnnex = true, .hasStonePaving = true,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    };
    VillageKit_DrawHouse(&inn);
    VillageKit_DrawStoneWell((Vector3){2899.0f, y, 267.5f}, 0.0f);
    VillageKit_DrawPavilion((Vector3){2899.0f, y, 267.5f}, 0.0f, 2.2f, 2.2f, false);

    const VillageHouseSpec antiqueShop = {
        .origin = {2914.0f, y, 265.5f}, .yawDeg = 0.0f,
        .width = 8.4f, .depth = 5.4f, .wallHeight = 2.50f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_TIMBER,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = false, .bays = 3,
    };
    VillageKit_DrawHouse(&antiqueShop);
    Post((Vector3){2914.0f, y, 269.2f}, (Vector3){2914.0f, y + 2.6f, 269.2f}, 0.06f, 0.05f, kWood);
    FinishBox(TEX_PLANK, 2914.0f, y + 2.2f, 269.3f, 0.85f, 0.50f, 0.08f, kWoodCut, kWood);
    VillageKit_DrawWaterJar((Vector3){2911.5f, y, 268.6f}, 0.35f);
    VillageKit_DrawWaterJar((Vector3){2916.5f, y, 268.6f}, 0.32f);

    const VillageHouseSpec musicShop = {
        .origin = {2914.0f, y, 284.5f}, .yawDeg = 180.0f,
        .width = 8.4f, .depth = 5.4f, .wallHeight = 2.45f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_TIMBER,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = false,
        .hasLamp = true, .hasBackFence = false, .bays = 3,
    };
    VillageKit_DrawHouse(&musicShop);
    Post((Vector3){2912.2f, y + 0.1f, 281.3f}, (Vector3){2912.2f, y + 1.65f, 281.3f}, 0.05f, 0.045f, kWood);
    Post((Vector3){2913.4f, y + 0.1f, 281.3f}, (Vector3){2913.4f, y + 1.65f, 281.3f}, 0.05f, 0.045f, kWood);
    Post((Vector3){2912.2f, y + 1.62f, 281.3f}, (Vector3){2913.4f, y + 1.62f, 281.3f}, 0.05f, 0.05f, kWood);
    VillageBake_EmitCylinder((Vector3){2912.8f, y + 1.15f, 281.3f}, 0.32f, 0.32f, 0.06f, 14, PhaseColor((Color){196, 154, 62, 255}));
    VillageKit_DrawStoneLantern((Vector3){2907.5f, y, 273.0f});
    VillageKit_DrawStoneLantern((Vector3){2920.5f, y, 278.0f});
}

static void DrawLamKinhWhiteBridge(void)
{
    // Cầu Bạch (Tiên Loan Kiều) arched covered bridge + kè đá bờ Sông Ngọc
    ImperialKit_DrawArchedBridge((Vector3){2970.0f, 12.8f, 225.0f}, 0.0f, 26.0f, 4.6f, 1.85f, LAM_KINH_RIVER_Y);
    // Stone embankments (kè đá xanh) lining both banks of Sông Ngọc deep into the riverbed
    ImperialKit_DrawStoneEmbankment((Vector3){2906.0f, 0.0f, 212.5f}, (Vector3){2966.5f, 0.0f, 212.5f}, 12.85f, 9.0f);
    ImperialKit_DrawStoneEmbankment((Vector3){2973.5f, 0.0f, 212.5f}, (Vector3){3034.0f, 0.0f, 212.5f}, 12.85f, 9.0f);
    ImperialKit_DrawStoneEmbankment((Vector3){2906.0f, 0.0f, 237.5f}, (Vector3){2966.5f, 0.0f, 237.5f}, 12.85f, 9.0f);
    ImperialKit_DrawStoneEmbankment((Vector3){2973.5f, 0.0f, 237.5f}, (Vector3){3034.0f, 0.0f, 237.5f}, 12.85f, 9.0f);
}

static void DrawLamKinhAncientWell(void)
{
    ImperialKit_DrawAncientWell((Vector3){2998.0f, 12.8f, 200.0f}, 0.0f);
}

static void DrawLamKinhNgoMon(void)
{
    ImperialKit_DrawNgoMonGate((Vector3){2970.0f, 12.8f, 186.0f}, 0.0f);
}

static void DrawLamKinhSanRongAndTree(void)
{
    // Sân Rồng (ceremonial courtyard) + Đường Thần Đạo + Đỉnh Đồng + Tả Vu / Hữu Vu + Cây Đa Ôm Cây Thị
    const float cx = 2970.0f, cy = 12.8f, cz = 160.0f;
    VillageKit_DrawAncientPaving((Vector3){cx, cy, cz}, 0.0f, 38.0f, 38.0f, VK_PAVING_DINH_FLAGSTONE, 621u);
    // Raised royal axial causeway (Đường Thần Đạo) linking Ngọ Môn -> Chính Điện Dragon Stairs
    FinishBox(TEX_STONE, cx, cy, cz + 1.0f, 6.2f, 0.14f, 34.0f, (Color){164, 166, 156, 255}, kStone);
    // Ceremonial imperial bronze tripod (Đỉnh đồng) on the central axis before Chính Điện
    ImperialKit_DrawBronzeTripod((Vector3){cx, cy + 0.14f, 148.5f});
    // Flanking ceremonial spirit pillars (Trụ biểu)
    ImperialKit_DrawSpiritPillar((Vector3){cx - 9.0f, cy, 174.0f}, 4.8f);
    ImperialKit_DrawSpiritPillar((Vector3){cx + 9.0f, cy, 174.0f}, 4.8f);

    ImperialKit_DrawCorridorHall((Vector3){cx - 22.5f, cy, cz},  90.0f, 24.0f, 5.4f); // Hữu Vu (West, facing East)
    ImperialKit_DrawCorridorHall((Vector3){cx + 22.5f, cy, cz}, -90.0f, 24.0f, 5.4f); // Tả Vu (East, facing West)
    // Persimmon companion trunk beside LAM_KINH_GARDEN_BANYAN at (2944, 174)
    const float gx = 2944.0f, gz = 174.0f;
    Post((Vector3){gx + 0.42f, cy - 0.1f, gz + 0.28f},
         (Vector3){gx + 0.10f, cy + 4.0f, gz + 0.06f}, 0.28f, 0.18f, (Color){78, 56, 42, 255});
    VillageKit_DrawStoneLantern((Vector3){cx - 5.2f, cy, cz + 14.0f});
    VillageKit_DrawStoneLantern((Vector3){cx + 5.2f, cy, cz + 14.0f});
    VillageKit_DrawStoneLantern((Vector3){cx - 5.2f, cy, cz - 11.0f});
    VillageKit_DrawStoneLantern((Vector3){cx + 5.2f, cy, cz - 11.0f});
}

static void DrawLamKinhPalace(void)
{
    ImperialKit_DrawChinhDienLamKinh((Vector3){2970.0f, 13.6f, 112.0f}, 0.0f, true);
}

static void DrawLamKinhThaiMieu(void)
{
    // Thái Miếu (Cửu Miếu): 9 DEM-grounded imperial ancestral halls arranged in an arc behind Chính Điện
    const float cx = 2970.0f, cz = 84.0f;
    for (int i = 0; i < 9; ++i) {
        const float angle = Lerp(PI * 0.10f, PI * 0.90f, (float)i / 8.0f);
        const float mx = cx - cosf(angle) * 48.0f;
        const float mz = cz - sinf(angle) * 34.0f;
        const float yawDeg = (angle - PI * 0.5f) * 180.0f / PI;
        const Vector3 pos = Grounded(mx, mz);
        ImperialKit_DrawThaiMieuHall(pos, yawDeg);
    }
    // Axial walkway & bronze tripod in front of central Thái Miếu
    const Vector3 mid = Grounded(cx, cz - 24.0f);
    VillageKit_DrawSteppingStones(Grounded(cx, cz - 2.0f), Grounded(cx, cz - 26.0f), 9, 691u);
    ImperialKit_DrawBronzeTripod(mid);
    VillageKit_DrawStoneLantern(Grounded(cx - 12.0f, cz - 26.0f));
    VillageKit_DrawStoneLantern(Grounded(cx + 12.0f, cz - 26.0f));
}

static void DrawLamKinhInnerWall(void)
{
    // Vòng Thành Nội — DEM-grounded brick-and-stone Hậu Lê inner citadel wall with deep bluestone foundations
    const float x0 = 2900.0f, x1 = 3040.0f, z0 = 34.0f, z1 = 186.0f;
    ImperialKit_DrawCitadelWallGrounded((Vector3){x0, 0.0f, z0}, (Vector3){x1, 0.0f, z0}, 3.2f, true, LamKinhGroundHeightCb, NULL);
    ImperialKit_DrawCitadelWallGrounded((Vector3){x0, 0.0f, z0}, (Vector3){x0, 0.0f, z1}, 3.0f, false, LamKinhGroundHeightCb, NULL);
    ImperialKit_DrawCitadelWallGrounded((Vector3){x1, 0.0f, z0}, (Vector3){x1, 0.0f, z1}, 3.0f, false, LamKinhGroundHeightCb, NULL);
    ImperialKit_DrawCitadelWallGrounded((Vector3){x0, 0.0f, z1}, (Vector3){2961.0f, 0.0f, z1}, 2.8f, true, LamKinhGroundHeightCb, NULL);
    ImperialKit_DrawCitadelWallGrounded((Vector3){2979.0f, 0.0f, z1}, (Vector3){x1, 0.0f, z1}, 2.8f, true, LamKinhGroundHeightCb, NULL);
}

static void DrawLamKinhVinhLang(void)
{
    ImperialKit_DrawVinhLang((Vector3){2862.0f, 16.2f, 158.0f}, 0.0f);
}

static void DrawLamKinhTimberYard(void)
{
    // Sân Tập Phường Thợ (Bà Sương) & Bãi Gỗ (Ep 6 Sec 6 & Sec 8)
    const float yx = 3042.0f, yy = 12.6f, yz = 264.0f;
    VillageKit_DrawPavilion((Vector3){yx - 6.5f, yy, yz - 5.5f}, 0.0f, 3.2f, 3.2f, true);
    for (int row = 0; row < 3; ++row) {
        const float lz = yz + 3.0f + (float)row * 1.4f;
        Post((Vector3){yx + 2.0f, yy + 0.22f, lz}, (Vector3){yx + 7.5f, yy + 0.22f, lz}, 0.20f, 0.20f, kWood);
        Post((Vector3){yx + 2.2f, yy + 0.56f, lz + 0.2f}, (Vector3){yx + 7.3f, yy + 0.56f, lz + 0.2f}, 0.18f, 0.18f, kWoodCut);
    }
    VillageKit_DrawOxCart((Vector3){yx - 4.0f, yy, yz + 5.0f}, 35.0f, true);
    VillageKit_DrawStoneLantern((Vector3){yx + 1.2f, yy, yz - 4.5f});
}

static void DrawLamKinhGroupCb(void *idxPtr);

static const VillageSceneGroup kLamKinhGroups[] = {
    {{{2822, 6, 236}, {2848, 22, 264}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)0, {0,0,0,0}},
    {{{2880, 8, 256}, {2934, 24, 294}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)1, {2899.0f, 14.4f, 267.5f, 2914.0f}},
    {{{2904, 6, 206}, {3036, 24, 244}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)2, {2967.2f, 13.8f, 239.0f, 2972.8f}},
    {{{2988, 8, 192}, {3008, 20, 210}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)3, {2994.2f, 13.8f, 196.2f, 3001.8f}},
    {{{2956, 8, 174}, {2984, 26, 198}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)4, {0,0,0,0}},
    {{{2938, 8, 140}, {3002, 24, 180}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)5, {2964.8f, 14.0f, 174.0f, 2975.2f}},
    {{{2942, 8, 82},  {2998, 30, 144}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)6, {0,0,0,0}},
    {{{2912, 10, 36}, {3028, 28, 88}},  DrawLamKinhGroupCb, NULL, (void *)(intptr_t)7, {2958.0f, 15.8f, 58.0f, 2982.0f}},
    {{{2896, 8, 30},  {3044, 26, 190}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)8, {0,0,0,0}},
    {{{2846, 10, 142},{2886, 28, 182}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)9, {0,0,0,0}},
    {{{3028, 8, 248}, {3058, 22, 280}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)10, {3043.2f, 13.7f, 259.5f, 3043.2f}},
};

enum { LAM_KINH_GROUP_COUNT = (int)(sizeof(kLamKinhGroups) / sizeof(kLamKinhGroups[0])) };

static void DrawLamKinhGroupCb(void *idxPtr)
{
    static void (*const kFns[LAM_KINH_GROUP_COUNT])(void) = {
        DrawLamKinhWoodBridge, DrawLamKinhOuterMarket, DrawLamKinhWhiteBridge, DrawLamKinhAncientWell,
        DrawLamKinhNgoMon, DrawLamKinhSanRongAndTree, DrawLamKinhPalace, DrawLamKinhThaiMieu,
        DrawLamKinhInnerWall, DrawLamKinhVinhLang, DrawLamKinhTimberYard,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < LAM_KINH_GROUP_COUNT && kFns[idx]) kFns[idx]();
    if (idx == 0) MapZoneData_DrawProps(&s_lamKinhPatchData, LamKinhGroundHeightCb, NULL);
}

static void LamKinhCitadel_CreateRocks(void)
{
    s_lamKinhRocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                              "assets/textures/rock_normal.png",
                                              "assets/textures/rock_roughness.png", 72);
    for (int i = 0; i < 64; ++i) {
        const uint32_t s = 7411u + (uint32_t)i * 53u;
        const float x = Lerp(2785.0f, 3125.0f, UnitHash(s));
        const float z = Lerp(20.0f, 335.0f, UnitHash(s + 11u));
        if (x > 2925.0f && x < 3018.0f && z > 30.0f && z < 212.0f) continue;
        if (x > 2876.0f && x < 2940.0f && z > 256.0f && z < 298.0f) continue;
        if (fabsf(z - LamKinhSongNgocCenterZ(x)) < 14.0f && x > 2845.0f && x < 3095.0f) continue;
        if (x > 2848.0f && x < 2904.0f && z > 202.0f && z < 246.0f) continue;
        Vector3 p, n;
        SampleGroundSurfaceLamKinhMap(x, z, &p, &n);
        if (p.y < LAM_KINH_RIVER_Y - 0.1f) continue;
        p.y -= 0.22f;
        const float r = 0.85f + 1.85f * UnitHash(s + 23u);
        const float h = r * (0.50f + 0.35f * UnitHash(s + 31u));
        MapProp_AddRockItem(&s_lamKinhRocks, p, r, h, 360.0f * UnitHash(s + 41u),
                            (i % 3 == 0) ? MAP_ROCK_RIVER_STONE : MAP_ROCK_BOULDER);
    }
}

static bool LamKinhCitadel_IsFoliageExcluded(float x, float z, void *user)
{
    (void)user;
    if (x > 2934.0f && x < 3008.0f && z > 36.0f && z < 208.0f) return true;  // Sân Rồng, Chính Điện, Thái Miếu
    if (x > 2880.0f && x < 2936.0f && z > 258.0f && z < 294.0f) return true; // Chợ Ngoài
    if (x > 2850.0f && x < 2884.0f && z > 144.0f && z < 178.0f) return true; // Vĩnh Lăng pad
    if (fabsf(z - LamKinhSongNgocCenterZ(x)) < 14.5f && x > 2845.0f && x < 3095.0f) return true;
    if (x > 2848.0f && x < 2904.0f && z > 202.0f && z < 246.0f) return true; // Hồ Tây
    return MapZoneData_IsFoliageExcluded(&s_lamKinhPatchData, x, z);
}

static bool LamKinhCitadel_LoadZone(void *user)
{
    (void)user;
    if (s_lamKinhLoaded) return true;
    VillageScene_Init(&s_lamKinhScene, kLamKinhGroups, LAM_KINH_GROUP_COUNT);
    s_lamKinhScene.coldBakeBudget = 2;
    if (s_region.heights) {
        MapProp_BuildRegionPatchMesh(&s_lamKinhPatch, false, 30.0f, CreatePatchGroundMeshCb, &s_lamKinhPatch);
        s_lamKinhGardenBanyan = MapProp_BakeLandmarkTreeLods(Grounded(2944.0f, 174.0f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.0f, .seed = 9187u,
            .barkStyle = MAP_BARK_MOSSY,
            .sampleGroundY = LamKinhGroundHeightCb,
        });
        // Sông Ngọc rendered with MAP_SURFACE_WATER ribbon (exact same high-quality river shader as Bãi Dâu!)
        Vector2 songNgocPts[13];
        for (int i = 0; i < 13; ++i) {
            const float x = Lerp(2856.0f, 3084.0f, (float)i / 12.0f);
            songNgocPts[i] = (Vector2){x, LamKinhSongNgocCenterZ(x)};
        }
        s_lamKinhRiverModel = MapProp_CreateRiverRibbon(songNgocPts, 13, 14.5f, LAM_KINH_RIVER_Y, 6,
                                                        (Color){118, 138, 114, 255}, (Color){50, 92, 96, 255}, 1.8f,
                                                        LamKinhGroundHeightCb, NULL);
        if (s_lamKinhRiverModel.meshCount > 0)
            s_lamKinhRiverBounds = GetModelBoundingBox(s_lamKinhRiverModel);

        // Hồ Tây (western lake feeding Sông Ngọc) + Giếng Cổ
        s_lamKinhWestLakeSurf = MapProp_CreateWaterPatch(
            (Vector3){2876.0f, LAM_KINH_RIVER_Y, 224.0f}, 52.0f, 40.0f,
            MapProp_DefaultPondWaterConfig((Vector3){2876.0f, LAM_KINH_RIVER_Y, 224.0f}, 26.0f, 20.0f, 9.2f, 8803u));
        s_lamKinhWellSurf = MapProp_CreateWaterSurface(
            MapProp_DefaultPondWaterConfig((Vector3){2998.0f, 13.05f, 200.0f}, 2.1f, 2.1f, 11.4f, 8807u));
        if (s_lamKinhWestLakeSurf.ready) {
            MapProp_UpdateWaterSurface(&s_lamKinhWestLakeSurf, 0.016f);
            MapProp_PrepareWaterSurface(&s_lamKinhWestLakeSurf);
        }
        if (s_lamKinhWellSurf.ready) {
            MapProp_UpdateWaterSurface(&s_lamKinhWellSurf, 0.016f);
            MapProp_PrepareWaterSurface(&s_lamKinhWellSurf);
        }
        LamKinhCitadel_CreateRocks();
    }

    s_lamKinhSolids.count = 0;
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2892.0f, 265.0f, 4.6f, 2.8f, 16.5f, false);  // Nhà Trọ Bà Đoan
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2914.0f, 265.5f, 4.2f, 2.7f, 16.5f, false);  // Tiệm Đồ Cổ Bác Ninh
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2914.0f, 284.5f, 4.2f, 2.7f, 16.5f, false);  // Xưởng Nhạc Cụ Bác Thuyên
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2998.0f, 197.7f, 2.4f, 0.45f, 13.6f, false); // Giếng Cổ north rim
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2998.0f, 202.3f, 2.4f, 0.45f, 13.6f, false); // Giếng Cổ south rim
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2965.1f, 186.0f, 2.6f, 5.5f, 18.0f, false);  // Ngọ Môn west wing
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2974.9f, 186.0f, 2.6f, 5.5f, 18.0f, false);  // Ngọ Môn east wing
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2944.0f, 174.0f, 1.0f, 1.0f, 20.0f, true);   // Cây đa ôm cây thị
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2947.5f, 160.0f, 2.7f, 12.0f, 17.0f, false); // Hữu Vu
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2992.5f, 160.0f, 2.7f, 12.0f, 17.0f, false); // Tả Vu
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2970.0f, 112.0f, 19.0f, 23.0f, 23.0f, false);// Chính Điện chữ Công
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2862.0f, 153.5f, 5.6f, 5.6f, 19.0f, false);  // Vĩnh Lăng tumulus
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2875.5f, 169.5f, 3.8f, 3.8f, 21.0f, false);  // Nhà Bia Vĩnh Lăng
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3046.5f, 268.4f, 3.0f, 2.0f, 14.5f, false);  // Bãi gỗ phường thợ
    MapZoneData_AddColliders(&s_lamKinhPatchData, &s_lamKinhSolids);
    s_lamKinhLoaded = true;
    return true;
}

static void LamKinhCitadel_UnloadZone(void *user)
{
    (void)user;
    VillageScene_Unload(&s_lamKinhScene);
    MapProp_UnloadLandmarkTree(&s_lamKinhGardenBanyan);
    if (s_lamKinhRiverModel.meshCount > 0) UnloadModel(s_lamKinhRiverModel);
    s_lamKinhRiverModel = (Model){0};
    MapProp_UnloadWaterSurface(&s_lamKinhWestLakeSurf);
    MapProp_UnloadWaterSurface(&s_lamKinhWellSurf);
    MapProp_UnloadRockSystem(&s_lamKinhRocks);
    s_lamKinhSolids.count = 0;
    s_lamKinhLoaded = false;
}

static void LamKinhCitadel_UpdateZone(float dt, Vector3 focus, void *user)
{
    (void)focus;
    (void)user;
    if (s_lamKinhWestLakeSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhWestLakeSurf, dt);
        MapProp_PrepareWaterSurface(&s_lamKinhWestLakeSurf);
    }
    if (s_lamKinhWellSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhWellSurf, dt);
        MapProp_PrepareWaterSurface(&s_lamKinhWellSurf);
    }
}

static void LamKinhCitadel_PrepareZone(Camera3D camera, const MapLightingController *lighting, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    MapProp_PrepareLandmarkTree(&s_lamKinhGardenBanyan, camera);
    if (!s_anyArchLoaded && s_villageStatic.shader.id != 0) {
        VillageScene_Sync(&s_lamKinhScene, lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
        s_villageCaster = (Shader){0};
    }
}

static void LamKinhCitadel_DrawOpaqueZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    VillageScene_DrawOpaque(&s_lamKinhScene, eye, s_villageStatic, surfaceState, s_villageDebug, useBaked);

    if (s_lamKinhGardenBanyan.detail.meshCount > 0) {
        const Vector3 center = Vector3Lerp(s_lamKinhGardenBanyan.bounds.min, s_lamKinhGardenBanyan.bounds.max, 0.5f);
        if (Vector3DistanceSqr(eye, center) < 240.0f * 240.0f && MapProp_IsBoxVisible(s_lamKinhGardenBanyan.bounds)) {
            BeginVillageReceiver(s_landmarkSurface, false);
            MapProp_DrawLandmarkTree(&s_lamKinhGardenBanyan, PhaseColor(WHITE), s_landmarkSurface.shader, (Shader){0}, false);
            if (s_landmarkSurface.shader.id) EndShaderMode();
        }
    }

    MapProp_DrawRockSystem(&s_lamKinhRocks, false);

    if (s_lamKinhRiverModel.meshCount > 0 && MapProp_IsBoxVisible(s_lamKinhRiverBounds)) {
        BeginVillageReceiver(s_villageWater, false);
        UploadRibbonWaterUniforms(eye);
        DrawVillageMesh(s_lamKinhRiverModel, PhaseColor(WHITE), s_villageWater.shader);
        if (s_villageWater.shader.id) EndShaderMode();
    }
    if (s_lamKinhWestLakeSurf.ready) MapProp_DrawWaterBed(&s_lamKinhWestLakeSurf, s_time);
    if (s_lamKinhWellSurf.ready) MapProp_DrawWaterBed(&s_lamKinhWellSurf, s_time);

    SyncVillageKitContext(false);
    s_villageReceivesShadow = true;
    VillageScene_DrawOverlayAndDynamic(&s_lamKinhScene, s_villageStatic, s_villageBatch,
                                       surfaceState, s_villageDebug, useBaked);
    s_villageReceivesShadow = false;
}

static void LamKinhCitadel_DrawTransparentZone(Vector3 eye, void *user)
{
    (void)eye;
    (void)user;
    if (!s_region.heights) return;
    if (s_lamKinhWestLakeSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhWestLakeSurf, s_time);
    if (s_lamKinhWellSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhWellSurf, s_time);
}

static void LamKinhCitadel_DrawCastersZone(Shader depth, bool staticPass, Matrix lightVP, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    VillageScene_DrawShadowCasters(&s_lamKinhScene, depth, staticPass, lightVP, useBaked);
    if (s_lamKinhGardenBanyan.detail.meshCount > 0 && MapProp_IsBoxInLight(s_lamKinhGardenBanyan.bounds, lightVP)) {
        MapProp_DrawLandmarkTree(&s_lamKinhGardenBanyan, WHITE, (Shader){0}, depth, staticPass);
    }
    MapProp_DrawRockSystemShadowCasters(&s_lamKinhRocks, depth);
}

static void LamKinhCitadel_ResolveCollisionZone(Vector3 *pos, float agentRadius, float stepHeight,
                                                float *inOutGroundY, void *user)
{
    (void)user;
    MapProp_ResolveSolidCollisions(&s_lamKinhSolids, pos, agentRadius, stepHeight, inOutGroundY,
                                   LamKinhGroundHeightCb, NULL);
}

static bool LamKinhCitadel_GetWaterInfoZone(float x, float z, float *outSurfaceY, float *outWaterDepth, void *user)
{
    (void)user;
    if (!s_region.heights) return false;
    if (x >= 2860.0f && x <= 3080.0f && z >= 205.0f && z <= 245.0f) {
        if (fabsf(z - LamKinhSongNgocCenterZ(x)) <= 13.5f) {
            if (outSurfaceY) *outSurfaceY = LAM_KINH_RIVER_Y;
            if (outWaterDepth) *outWaterDepth = fmaxf(0.15f, LAM_KINH_RIVER_Y - BlendedHeight(x, z));
            return true;
        }
    }
    if (x >= 2850.0f && x <= 2902.0f && z >= 204.0f && z <= 244.0f) {
        if (outSurfaceY) *outSurfaceY = LAM_KINH_RIVER_Y;
        if (outWaterDepth) *outWaterDepth = fmaxf(0.15f, LAM_KINH_RIVER_Y - BlendedHeight(x, z));
        return true;
    }
    return false;
}

static void DrawLamKinhProxySilhouette(void *user)
{
    (void)user;
    // Ultra-low-poly distant HLOD silhouette (~60 tris) visible from 0.7..4.5 km away
    const Color wallCol = PhaseColor((Color){158, 72, 54, 255});
    const Color roofCol = PhaseColor((Color){186, 134, 52, 255});
    const Color stoneCol = PhaseColor((Color){142, 138, 126, 255});
    // Chính Điện Lam Kinh (center 2970, 112)
    VillageBake_EmitCube((Vector3){2970.0f, 16.5f, 112.0f}, 34.0f, 5.8f, 22.0f, wallCol);
    VillageBake_EmitCube((Vector3){2970.0f, 21.2f, 112.0f}, 38.0f, 3.6f, 25.0f, roofCol);
    // Thái Miếu rear arc (2970, 56)
    VillageBake_EmitCube((Vector3){2970.0f, 17.4f, 56.0f}, 76.0f, 4.6f, 10.0f, wallCol);
    VillageBake_EmitCube((Vector3){2970.0f, 20.8f, 56.0f}, 80.0f, 2.8f, 12.0f, roofCol);
    // Ngọ Môn gate (2970, 186)
    VillageBake_EmitCube((Vector3){2970.0f, 15.6f, 186.0f}, 16.0f, 5.2f, 8.0f, stoneCol);
    VillageBake_EmitCube((Vector3){2970.0f, 19.6f, 186.0f}, 18.0f, 2.8f, 10.0f, roofCol);
    // Vĩnh Lăng tumulus & pavilion (2862, 158)
    VillageBake_EmitCube((Vector3){2862.0f, 18.2f, 158.0f}, 12.0f, 4.2f, 12.0f, stoneCol);
    VillageBake_EmitCube((Vector3){2875.5f, 19.5f, 169.5f}, 7.5f, 5.5f, 7.5f, roofCol);
}

static const VillageSceneGroup kLamKinhProxyGroups[1] = {
    {{{2845.0f, 10.0f, 40.0f}, {3045.0f, 28.0f, 205.0f}}, DrawLamKinhProxySilhouette, NULL, NULL, {0,0,0,0}},
};

static void LamKinhCitadel_DrawProxyZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights || s_villageStatic.shader.id == 0) return;
    if (!s_lamKinhProxyInit) {
        VillageScene_Init(&s_lamKinhProxyScene, kLamKinhProxyGroups, 1);
        s_lamKinhProxyInit = true;
    }
    VillageScene_Sync(&s_lamKinhProxyScene, &s_lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    s_villageCaster = (Shader){0};
    VillageScene_DrawOpaque(&s_lamKinhProxyScene, eye, s_villageStatic, surfaceState, s_villageDebug, true);
}

static void LamKinhCitadel_UnloadProxy(void)
{
    if (s_lamKinhProxyInit) {
        VillageScene_Unload(&s_lamKinhProxyScene);
        s_lamKinhProxyInit = false;
    }
}

static void LamKinhCitadel_RegisterZone(MapWorldStream *stream)
{
    MapProp_InitRegionPatch(&s_lamKinhPatch, 2760.0f, 0.0f, 3150.0f, 360.0f, 2.5f);
    MapWorldStream_RegisterZone(stream, &(MapWorldZoneDesc){
        .id = "thanh_lam_kinh",
        .minX = 2760.0f, .minZ = 0.0f, .maxX = 3150.0f, .maxZ = 360.0f,
        .loadRadius = 600.0f,
        .unloadRadius = 740.0f,
        .proxyRadius = 4500.0f,
        .alwaysResident = false,
        .terrainPatch = &s_lamKinhPatch,
        .vtable = {
            .shapeHeight = LamKinh_ShapeHeight,
            .getWaterInfo = LamKinhCitadel_GetWaterInfoZone,
            .isFoliageExcluded = LamKinhCitadel_IsFoliageExcluded,
            .load = LamKinhCitadel_LoadZone,
            .unload = LamKinhCitadel_UnloadZone,
            .update = LamKinhCitadel_UpdateZone,
            .prepareFrame = LamKinhCitadel_PrepareZone,
            .drawOpaque = LamKinhCitadel_DrawOpaqueZone,
            .drawTransparent = LamKinhCitadel_DrawTransparentZone,
            .drawCasters = LamKinhCitadel_DrawCastersZone,
            .resolveCollision = LamKinhCitadel_ResolveCollisionZone,
            .drawProxy = LamKinhCitadel_DrawProxyZone,
        },
        .user = NULL,
    });
}
