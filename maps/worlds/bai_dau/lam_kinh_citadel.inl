// Thành Lam Kinh — Historical & Archaeological South-North Axial Layout + Ch01 Ep06
// Constructed via maps/toolkit/map_imperial_kit.h & map_village_kit.h on Copernicus DEM.
//   +X = East, -X = West, +Z = South (Minh Đường / Sông Ngọc), -Z = North (Tựa Sơn / Núi Dầu)
// Included by maps/worlds/bai_dau/bai_dau.c.

#define LAM_KINH_RIVER_Y 11.40f

static VillageScene s_lamKinhScene;
static MapWaterSurface s_lamKinhRiverSurf;
static MapWaterSurface s_lamKinhWestLakeSurf;
static MapWaterSurface s_lamKinhWellSurf;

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

static float LamKinh_ShapeHeight(float x, float z, float demY)
{
    if (x < 2750.0f || x > 3160.0f || z < 10.0f || z > 340.0f) return demY;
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
    // Sông Ngọc channel — wide enough for 30m DEM grid vertices at z=210 & z=240 to carve cleanly!
    const float riverX = Smooth(2840.0f, 2862.0f, x) * (1.0f - Smooth(3078.0f, 3100.0f, x));
    const float riverDist = fabsf(z - LamKinhSongNgocCenterZ(x));
    y = Lerp(y, 9.10f, (1.0f - Smooth(15.0f, 32.0f, riverDist)) * riverX);
    // Hồ Tây (western lake feeding Sông Ngọc)
    y = Lerp(y, 9.20f, LamKinhRectMask(x, z, 2848.0f, 2904.0f, 202.0f, 246.0f, 10.0f));
    return y;
}

static bool LamKinh_InRange(Vector3 eye)
{
    const float dx = eye.x - 2965.0f;
    const float dz = eye.z - 170.0f;
    return dx * dx + dz * dz <= 680.0f * 680.0f;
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
}

static void LamKinhCitadel_Init(bool hasRegion)
{
    VillageScene_Init(&s_lamKinhScene, kLamKinhGroups, LAM_KINH_GROUP_COUNT);
    if (!hasRegion) return;
    s_landmarks[LAM_KINH_GARDEN_BANYAN] = MapProp_BakeLandmarkTreeLods(Grounded(2944.0f, 174.0f), (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.0f, .seed = 9187u,
        .barkStyle = MAP_BARK_MOSSY,
        .sampleGroundY = LamKinhGroundHeightCb,
    });
    // Sông Ngọc (E-W bow across south front) + Hồ Tây (western lake) + Giếng Cổ
    s_lamKinhRiverSurf = MapProp_CreateWaterPatch(
        (Vector3){2970.0f, LAM_KINH_RIVER_Y, 225.0f}, 180.0f, 28.0f,
        MapProp_DefaultPondWaterConfig((Vector3){2970.0f, LAM_KINH_RIVER_Y, 225.0f}, 90.0f, 14.0f, 9.1f, 8801u));
    s_lamKinhWestLakeSurf = MapProp_CreateWaterPatch(
        (Vector3){2876.0f, LAM_KINH_RIVER_Y, 224.0f}, 52.0f, 40.0f,
        MapProp_DefaultPondWaterConfig((Vector3){2876.0f, LAM_KINH_RIVER_Y, 224.0f}, 26.0f, 20.0f, 9.2f, 8803u));
    s_lamKinhWellSurf = MapProp_CreateWaterSurface(
        MapProp_DefaultPondWaterConfig((Vector3){2998.0f, 13.05f, 200.0f}, 2.1f, 2.1f, 11.4f, 8807u));

    // Solid colliders
    AddSolid(2892.0f, 265.0f, 4.6f, 2.8f, 16.5f, false);  // Nhà Trọ Bà Đoan
    AddSolid(2914.0f, 265.5f, 4.2f, 2.7f, 16.5f, false);  // Tiệm Đồ Cổ Bác Ninh
    AddSolid(2914.0f, 284.5f, 4.2f, 2.7f, 16.5f, false);  // Xưởng Nhạc Cụ Bác Thuyên
    AddSolid(2998.0f, 197.7f, 2.4f, 0.45f, 13.6f, false); // Giếng Cổ north rim
    AddSolid(2998.0f, 202.3f, 2.4f, 0.45f, 13.6f, false); // Giếng Cổ south rim
    AddSolid(2965.1f, 186.0f, 2.6f, 5.5f, 18.0f, false);  // Ngọ Môn west wing
    AddSolid(2974.9f, 186.0f, 2.6f, 5.5f, 18.0f, false);  // Ngọ Môn east wing
    AddSolid(2944.0f, 174.0f, 1.0f, 1.0f, 20.0f, true);   // Cây đa ôm cây thị
    AddSolid(2947.5f, 160.0f, 2.7f, 12.0f, 17.0f, false); // Hữu Vu
    AddSolid(2992.5f, 160.0f, 2.7f, 12.0f, 17.0f, false); // Tả Vu
    AddSolid(2970.0f, 112.0f, 19.0f, 23.0f, 23.0f, false);// Chính Điện chữ Công
    AddSolid(2862.0f, 153.5f, 5.6f, 5.6f, 19.0f, false);  // Vĩnh Lăng tumulus
    AddSolid(2875.5f, 169.5f, 3.8f, 3.8f, 21.0f, false);  // Nhà Bia Vĩnh Lăng
    AddSolid(3046.5f, 268.4f, 3.0f, 2.0f, 14.5f, false);  // Bãi gỗ phường thợ
}

static void LamKinhCitadel_Update(float dt)
{
    if (s_lamKinhRiverSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhRiverSurf, dt);
        MapProp_PrepareWaterSurface(&s_lamKinhRiverSurf);
    }
    if (s_lamKinhWestLakeSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhWestLakeSurf, dt);
        MapProp_PrepareWaterSurface(&s_lamKinhWestLakeSurf);
    }
    if (s_lamKinhWellSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhWellSurf, dt);
        MapProp_PrepareWaterSurface(&s_lamKinhWellSurf);
    }
}

static void LamKinhCitadel_SyncAndPrepare(const MapLightingController *lighting, Vector3 eye)
{
    if (s_region.heights && LamKinh_InRange(eye)) {
        VillageScene_Sync(&s_lamKinhScene, lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
    }
}

static void LamKinhCitadel_Draw(Vector3 eye, MapSurfaceShader staticShader, MapSurfaceShader batchShader,
                                const MapSurfaceLightingState *surfaceState, int debugView, bool useBaked)
{
    if (!s_region.heights || !LamKinh_InRange(eye)) return;
    VillageScene_DrawOpaque(&s_lamKinhScene, eye, staticShader, surfaceState, debugView, useBaked);
    SyncVillageKitContext(false);
    s_villageReceivesShadow = true;
    VillageScene_DrawOverlayAndDynamic(&s_lamKinhScene, staticShader, batchShader, surfaceState, debugView, useBaked);
    s_villageReceivesShadow = false;
}

static void LamKinhCitadel_DrawTransparent(Vector3 eye)
{
    if (!s_region.heights || !LamKinh_InRange(eye)) return;
    if (s_lamKinhRiverSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhRiverSurf, s_time);
    if (s_lamKinhWestLakeSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhWestLakeSurf, s_time);
    if (s_lamKinhWellSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhWellSurf, s_time);
}

static void LamKinhCitadel_DrawCasters(Shader depth, bool staticPass, Matrix lightVP, bool useBaked)
{
    if (!s_region.heights) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    if (!LamKinh_InRange(eye)) return;
    VillageScene_DrawShadowCasters(&s_lamKinhScene, depth, staticPass, lightVP, useBaked);
}

static bool LamKinhCitadel_GetWaterInfo(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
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

static void LamKinhCitadel_Unload(void)
{
    VillageScene_Unload(&s_lamKinhScene);
    MapProp_UnloadWaterSurface(&s_lamKinhRiverSurf);
    MapProp_UnloadWaterSurface(&s_lamKinhWestLakeSurf);
    MapProp_UnloadWaterSurface(&s_lamKinhWellSurf);
}
