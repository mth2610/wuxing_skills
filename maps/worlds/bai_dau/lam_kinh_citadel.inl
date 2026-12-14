// Thành Lam Kinh — Historical & Archaeological South-North Axial Layout + Ch01 Ep06
// Grounded on Copernicus DEM (elevation.bin) around (2970, 120..268):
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
    return 232.0f - 8.0f * cosf((x - 2970.0f) * 0.012f);
}

static float LamKinh_ShapeHeight(float x, float z, float demY)
{
    if (x < 2750.0f || x > 3160.0f || z < 10.0f || z > 340.0f) return demY;
    float y = demY;
    // Chợ Ngoài & Ngõ Bác Ninh / Bà Đoan (south of Sông Ngọc)
    y = Lerp(y, 13.2f, LamKinhRectMask(x, z, 2880.0f, 2934.0f, 250.0f, 288.0f, 10.0f));
    // Ngọ Môn, Giếng Cổ & Sân Rồng terrace
    y = Lerp(y, 12.6f, LamKinhRectMask(x, z, 2938.0f, 3008.0f, 148.0f, 214.0f, 10.0f));
    // Chính Điện Lam Kinh (chữ Công) terrace — slightly elevated above Sân Rồng
    y = Lerp(y, 13.6f, LamKinhRectMask(x, z, 2934.0f, 3006.0f, 92.0f, 148.0f, 9.0f));
    // Thái Miếu (Cửu Miếu) rear arc terrace at foot of Núi Dầu
    y = Lerp(y, 14.6f, LamKinhRectMask(x, z, 2912.0f, 3028.0f, 42.0f, 92.0f, 10.0f));
    // Vĩnh Lăng western hill terrace
    y = Lerp(y, 16.2f, LamKinhRectMask(x, z, 2844.0f, 2882.0f, 144.0f, 186.0f, 10.0f));
    // Sân Tập Phường Thợ & Bãi Gỗ (east of Cầu Bạch)
    y = Lerp(y, 12.2f, LamKinhRectMask(x, z, 3022.0f, 3064.0f, 238.0f, 274.0f, 9.0f));
    // Sông Ngọc channel (E-W bow)
    const float riverX = Smooth(2840.0f, 2860.0f, x) * (1.0f - Smooth(3080.0f, 3100.0f, x));
    const float riverDist = fabsf(z - LamKinhSongNgocCenterZ(x));
    y = Lerp(y, 9.20f, (1.0f - Smooth(6.0f, 15.0f, riverDist)) * riverX);
    // Hồ Tây (western lake feeding Sông Ngọc)
    const float lakeMask = LamKinhRectMask(x, z, 2852.0f, 2902.0f, 206.0f, 242.0f, 8.0f);
    y = Lerp(y, 9.35f, lakeMask);
    return y;
}

static bool LamKinh_InRange(Vector3 eye)
{
    const float dx = eye.x - 2965.0f;
    const float dz = eye.z - 175.0f;
    return dx * dx + dz * dz <= 650.0f * 650.0f;
}

static void DrawLamKinhWoodBridge(void)
{
    // Cầu Gỗ & biển Lam Sơn lộ (Ep 6 Sec 0)
    const Vector3 g = Grounded(2835.0f, 245.0f);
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
    const float y = 13.2f;
    VillageKit_DrawAncientPaving((Vector3){2905.0f, y, 268.0f}, 0.0f, 38.0f, 8.5f, VK_PAVING_COURTYARD_BRICK, 501u);
    VillageKit_DrawMarketStall((Vector3){2886.0f, y, 262.0f}, 180.0f, 503u);
    VillageKit_DrawMarketStall((Vector3){2892.0f, y, 274.5f}, 0.0f, 507u);
    VillageKit_DrawMarketStall((Vector3){2925.0f, y, 274.5f}, 0.0f, 511u);

    // Nhà Trọ Bên Giếng (Bà Đoan)
    const VillageHouseSpec inn = {
        .origin = {2892.0f, y, 257.0f}, .yawDeg = 0.0f,
        .width = 9.2f, .depth = 5.6f, .wallHeight = 2.45f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasKitchenAnnex = true, .hasStonePaving = true,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    };
    VillageKit_DrawHouse(&inn);
    VillageKit_DrawStoneWell((Vector3){2899.0f, y, 259.5f}, 0.0f);
    VillageKit_DrawPavilion((Vector3){2899.0f, y, 259.5f}, 0.0f, 2.2f, 2.2f, false);

    // Tiệm Đồ Cổ Bác Ninh (biển hình cân và chum)
    const VillageHouseSpec antiqueShop = {
        .origin = {2914.0f, y, 257.5f}, .yawDeg = 0.0f,
        .width = 8.4f, .depth = 5.4f, .wallHeight = 2.50f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_TIMBER,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = true,
        .hasLamp = true, .hasBackFence = false, .bays = 3,
    };
    VillageKit_DrawHouse(&antiqueShop);
    Post((Vector3){2914.0f, y, 261.2f}, (Vector3){2914.0f, y + 2.6f, 261.2f}, 0.06f, 0.05f, kWood);
    FinishBox(TEX_PLANK, 2914.0f, y + 2.2f, 261.3f, 0.85f, 0.50f, 0.08f, kWoodCut, kWood);
    VillageKit_DrawWaterJar((Vector3){2911.5f, y, 260.6f}, 0.35f);
    VillageKit_DrawWaterJar((Vector3){2916.5f, y, 260.6f}, 0.32f);

    // Xưởng Nhạc Cụ Bác Thuyên (đối diện tiệm Bác Ninh)
    const VillageHouseSpec musicShop = {
        .origin = {2914.0f, y, 276.5f}, .yawDeg = 180.0f,
        .width = 8.4f, .depth = 5.4f, .wallHeight = 2.45f,
        .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_TIMBER,
        .hasVeranda = true, .hasStonePaving = true, .hasWaterJar = false,
        .hasLamp = true, .hasBackFence = false, .bays = 3,
    };
    VillageKit_DrawHouse(&musicShop);
    Post((Vector3){2912.2f, y + 0.1f, 273.3f}, (Vector3){2912.2f, y + 1.65f, 273.3f}, 0.05f, 0.045f, kWood);
    Post((Vector3){2913.4f, y + 0.1f, 273.3f}, (Vector3){2913.4f, y + 1.65f, 273.3f}, 0.05f, 0.045f, kWood);
    Post((Vector3){2912.2f, y + 1.62f, 273.3f}, (Vector3){2913.4f, y + 1.62f, 273.3f}, 0.05f, 0.05f, kWood);
    VillageBake_EmitCylinder((Vector3){2912.8f, y + 1.15f, 273.3f}, 0.32f, 0.32f, 0.06f, 14, PhaseColor((Color){196, 154, 62, 255}));
    VillageKit_DrawStoneLantern((Vector3){2907.5f, y, 265.0f});
    VillageKit_DrawStoneLantern((Vector3){2920.5f, y, 270.0f});
}

static void DrawLamKinhWhiteBridge(void)
{
    // Cầu Bạch / Tiên Loan Kiều — North-South axis across Sông Ngọc ("thượng gia hạ kiều")
    const float cx = 2970.0f, cz = 224.0f;
    const float deckY = LAM_KINH_RIVER_Y + 1.65f;
    const Color stone = {132, 130, 118, 255};
    const Color redWood = {138, 48, 36, 255};
    // North & South stone abutments
    FinishBox(TEX_STONE, cx, LAM_KINH_RIVER_Y - 1.2f, cz + 12.0f, 5.4f, 2.8f, 3.8f, stone, kStone);
    FinishBox(TEX_STONE, cx, LAM_KINH_RIVER_Y - 1.2f, cz - 12.0f, 5.4f, 2.8f, 3.8f, stone, kStone);
    // Arched bridge deck segments
    FinishBox(TEX_PLANK, cx, deckY - 0.18f, cz, 4.4f, 0.24f, 22.0f, (Color){142, 108, 76, 255}, kWood);
    for (int i = 0; i < 6; ++i) {
        const float pz = cz - 9.0f + (float)i * 3.6f;
        Post((Vector3){cx - 1.9f, deckY, pz}, (Vector3){cx - 1.9f, deckY + 2.65f, pz}, 0.11f, 0.10f, redWood);
        Post((Vector3){cx + 1.9f, deckY, pz}, (Vector3){cx + 1.9f, deckY + 2.65f, pz}, 0.11f, 0.10f, redWood);
    }
    Box(cx - 1.9f, deckY + 0.78f, cz, 0.12f, 0.12f, 21.5f, redWood);
    Box(cx + 1.9f, deckY + 0.78f, cz, 0.12f, 0.12f, 21.5f, redWood);
    Roof(cx, deckY + 2.65f, cz, 5.6f, 23.6f, 1.38f, ROOF_DINH);
    VillageKit_DrawStoneLantern((Vector3){cx - 2.8f, deckY - 0.1f, cz + 13.4f});
    VillageKit_DrawStoneLantern((Vector3){cx + 2.8f, deckY - 0.1f, cz - 13.4f});
}

static void DrawLamKinhAncientWell(void)
{
    // Giếng Cổ Lam Kinh (northeast of Cầu Bạch, outside Ngọ Môn)
    const float wx = 2996.0f, wy = 12.6f, wz = 208.0f;
    const Color rimStone = {124, 126, 114, 255};
    VillageKit_DrawAncientPaving((Vector3){wx, wy, wz}, 0.0f, 10.5f, 10.5f, VK_PAVING_DINH_FLAGSTONE, 601u);
    FinishBox(TEX_STONE, wx, wy, wz - 2.1f, 4.8f, 0.68f, 0.65f, rimStone, kStone);
    FinishBox(TEX_STONE, wx, wy, wz + 2.1f, 4.8f, 0.68f, 0.65f, rimStone, kStone);
    FinishBox(TEX_STONE, wx - 2.1f, wy, wz, 0.65f, 0.68f, 3.6f, rimStone, kStone);
    FinishBox(TEX_STONE, wx + 2.1f, wy, wz, 0.65f, 0.68f, 3.6f, rimStone, kStone);
    FinishBox(TEX_STONE, wx - 1.35f, wy - 0.16f, wz, 0.85f, 0.20f, 1.4f, rimStone, kStone);
    FinishBox(TEX_STONE, wx - 0.85f, wy - 0.34f, wz, 0.70f, 0.20f, 1.4f, rimStone, kStone);
    VillageKit_DrawStoneLantern((Vector3){wx - 3.6f, wy, wz - 3.6f});
    VillageKit_DrawStoneLantern((Vector3){wx + 3.6f, wy, wz + 3.6f});
}

static void DrawLamKinhNgoMon(void)
{
    // Nghi Môn / Ngọ Môn (archaeological 14m wide x 11m deep, 3 bays, facing South, đôi nghê đá)
    const float gx = 2970.0f, gy = 12.6f, gz = 194.0f;
    const Color stone = {138, 136, 124, 255};
    const Color redWood = {144, 46, 34, 255};
    VillageKit_DrawAncientPaving((Vector3){gx, gy, gz}, 0.0f, 18.0f, 14.0f, VK_PAVING_DINH_FLAGSTONE, 613u);
    // Flanking stone plinths (central bay 4.6m wide, side bays 3.5m each -> 14m total)
    FinishBox(TEX_STONE, gx - 5.2f, gy, gz, 5.2f, 0.70f, 11.0f, stone, kStone);
    FinishBox(TEX_STONE, gx + 5.2f, gy, gz, 5.2f, 0.70f, 11.0f, stone, kStone);
    for (int side = -1; side <= 1; side += 2) {
        const float xc = gx + (float)side * 2.5f;
        Post((Vector3){xc, gy + 0.70f, gz - 2.8f}, (Vector3){xc, gy + 4.5f, gz - 2.8f}, 0.24f, 0.22f, redWood);
        Post((Vector3){xc, gy + 0.70f, gz + 2.8f}, (Vector3){xc, gy + 4.5f, gz + 2.8f}, 0.24f, 0.22f, redWood);
    }
    Roof(gx, gy + 4.5f, gz, 15.6f, 11.8f, 1.95f, ROOF_DINH);
    Roof(gx, gy + 5.9f, gz, 9.8f, 6.8f, 1.35f, ROOF_DINH);
    // Đôi nghê đá (stone guardian lions) flanking the south approach
    for (int side = -1; side <= 1; side += 2) {
        const float nx = gx + (float)side * 3.4f, nz = gz + 6.8f;
        FinishBox(TEX_STONE, nx, gy, nz, 1.0f, 0.45f, 1.2f, stone, kStone);
        VillageBake_EmitSphereEx((Vector3){nx, gy + 0.85f, nz}, 0.42f, 6, 7, PhaseColor(stone));
    }
    VillageKit_DrawFestivalFlag((Vector3){gx - 6.2f, gy, gz + 6.2f}, 5.6f, (Color){188, 44, 34, 255}, 0.3f);
    VillageKit_DrawFestivalFlag((Vector3){gx + 6.2f, gy, gz + 6.2f}, 5.6f, (Color){214, 158, 40, 255}, 1.7f);
}

static void DrawLamKinhSanRongAndTree(void)
{
    // Sân Rồng (ceremonial courtyard), Tả Vu / Hữu Vu corridors, and Cây Đa Ôm Cây Thị
    const float cx = 2970.0f, cy = 12.6f, cz = 168.0f;
    VillageKit_DrawAncientPaving((Vector3){cx, cy, cz}, 0.0f, 34.0f, 36.0f, VK_PAVING_DINH_FLAGSTONE, 621u);
    // Tả Vu (East) & Hữu Vu (West) side corridors framing Sân Rồng
    for (int side = -1; side <= 1; side += 2) {
        const float vx = cx + (float)side * 22.0f;
        FinishBox(TEX_STONE, vx, cy, cz, 5.2f, 0.45f, 24.0f, (Color){138, 136, 124, 255}, kStone);
        for (int b = -2; b <= 2; ++b) {
            const float bz = cz + (float)b * 5.0f;
            TimberColumn(vx - (float)side * 1.8f, cy + 0.45f, bz, cy + 3.1f, 0.16f);
            TimberColumn(vx + (float)side * 1.8f, cy + 0.45f, bz, cy + 3.1f, 0.16f);
        }
        FinishBox(TEX_WALL, vx + (float)side * 2.1f, cy + 0.45f, cz, 0.24f, 2.5f, 22.5f, (Color){132, 62, 46, 255}, kTile);
        Roof(vx, cy + 3.1f, cz, 6.4f, 25.5f, 1.25f, ROOF_DINH);
    }
    // Persimmon companion trunk beside LAM_KINH_GARDEN_BANYAN at (2944, 182)
    const float gx = 2944.0f, gz = 182.0f;
    Post((Vector3){gx + 0.42f, cy - 0.1f, gz + 0.28f},
         (Vector3){gx + 0.10f, cy + 4.0f, gz + 0.06f}, 0.28f, 0.18f, (Color){78, 56, 42, 255});
    VillageKit_DrawStoneLantern((Vector3){cx - 5.2f, cy, cz + 14.0f});
    VillageKit_DrawStoneLantern((Vector3){cx + 5.2f, cy, cz + 14.0f});
}

static void DrawLamKinhPalace(void)
{
    // Chính Điện Lam Kinh — Kiểu Chữ Công (工): Quang Đức (Tiền), Sùng Hiếu (Trung), Diên Khánh (Hậu)
    // Raised stone terrace + thân rồng đá stairs + massive lim columns (diameter ~0.72m)
    const float px = 2970.0f, py = 13.6f, pz = 118.0f;
    const Color stone = {144, 142, 128, 255};
    const Color dragonStone = {166, 162, 148, 255};
    const Color limWood = {76, 52, 38, 255};

    // Grand stepped stone foundation terrace (42m E-W x 50m N-S)
    FinishBox(TEX_STONE, px, py, pz, 42.0f, 0.70f, 50.0f, stone, kStone);
    FinishBox(TEX_STONE, px, py + 0.70f, pz, 38.0f, 0.60f, 46.0f, (Color){168, 164, 148, 255}, kStone);

    // South central stairs & two flanking "thân rồng đá" (stone dragon balustrades) facing Sân Rồng
    for (int s = 0; s < 5; ++s) {
        FinishBox(TEX_STONE, px, py + 0.18f * (float)s, pz + 25.8f - (float)s * 0.55f,
                  7.4f, 0.25f, 0.65f, stone, kStone);
    }
    for (int side = -1; side <= 1; side += 2) {
        const float dx = px + (float)side * 4.0f;
        Post((Vector3){dx, py + 0.22f, pz + 26.4f}, (Vector3){dx, py + 1.45f, pz + 23.2f}, 0.26f, 0.24f, dragonStone);
        VillageBake_EmitSphereEx((Vector3){dx, py + 0.48f, pz + 26.4f}, 0.36f, 6, 7, PhaseColor(dragonStone));
    }

    const float floorY = py + 1.30f;
    const float beamY = floorY + 4.40f;

    // 1. Tiền Điện — Điện Quang Đức (z = 136, wide cross-bar of 工)
    for (int ix = -3; ix <= 3; ++ix) {
        for (int iz = -1; iz <= 1; ++iz)
            TimberColumn(px + (float)ix * 4.8f, floorY, 136.0f + (float)iz * 4.4f, beamY + 0.15f, 0.34f);
    }
    Roof(px, beamY + 0.15f, 136.0f, 34.0f, 12.5f, 2.4f, ROOF_DINH);
    Roof(px, beamY + 1.85f, 136.0f, 24.0f, 8.2f, 1.7f, ROOF_DINH);

    // 2. Trung Điện — Điện Sùng Hiếu (z = 118, central waist of 工)
    for (int ix = -1; ix <= 1; ++ix) {
        for (int iz = -1; iz <= 1; ++iz)
            TimberColumn(px + (float)ix * 5.2f, floorY, 118.0f + (float)iz * 5.2f, beamY + 0.25f, 0.36f);
    }
    Roof(px, beamY + 0.25f, 118.0f, 16.5f, 22.0f, 2.6f, ROOF_DINH);

    // 3. Hậu Điện — Điện Diên Khánh (z = 100, rear cross-bar of 工)
    for (int ix = -3; ix <= 3; ++ix) {
        for (int iz = -1; iz <= 1; ++iz)
            TimberColumn(px + (float)ix * 4.4f, floorY, 100.0f + (float)iz * 4.2f, beamY + 0.15f, 0.34f);
    }
    FinishBox(TEX_WALL, px, floorY, 95.2f, 27.0f, 3.8f, 0.32f, (Color){132, 62, 46, 255}, kTile);
    Roof(px, beamY + 0.15f, 100.0f, 31.0f, 12.0f, 2.3f, ROOF_DINH);

    // Ep 6 Sec 4: Side-corridor roof repair scaffolding & stacked lim beams (Liên's work site)
    for (int i = 0; i < 3; ++i) {
        const float sx = px + 18.8f;
        const float sz = 131.0f + (float)i * 4.5f;
        Post((Vector3){sx, py, sz}, (Vector3){sx, py + 4.2f, sz}, 0.06f, 0.055f, kBamboo);
    }
    Post((Vector3){px + 18.8f, py + 2.8f, 130.0f}, (Vector3){px + 18.8f, py + 2.8f, 141.0f}, 0.055f, 0.055f, kBamboo);
    for (int b = 0; b < 3; ++b) {
        Post((Vector3){px + 11.0f + (float)b * 0.52f, py + 0.25f, 148.0f},
             (Vector3){px + 11.0f + (float)b * 0.52f, py + 0.25f, 153.0f}, 0.22f, 0.22f, limWood);
    }
}

static void DrawLamKinhThaiMieu(void)
{
    // Thái Miếu (Cửu Miếu): 9 ancestral temple buildings arranged in an arc behind Chính Điện (z = 48..84)
    const float cx = 2970.0f, cy = 14.6f, cz = 88.0f;
    const Color stone = {138, 136, 124, 255};
    for (int i = 0; i < 9; ++i) {
        const float angle = Lerp(PI * 0.12f, PI * 0.88f, (float)i / 8.0f);
        const float mx = cx - cosf(angle) * 44.0f;
        const float mz = cz - sinf(angle) * 32.0f;
        const float yawDeg = (angle - PI * 0.5f) * 180.0f / PI;
        FinishBox(TEX_STONE, mx, cy, mz, 7.2f, 0.45f, 5.6f, stone, kStone);
        const VillageHouseSpec temple = {
            .origin = {mx, cy + 0.45f, mz}, .yawDeg = yawDeg,
            .width = 6.4f, .depth = 4.6f, .wallHeight = 2.35f,
            .roofStyle = VK_ROOF_CLAY_TILE, .wallStyle = VK_WALL_TIMBER,
            .hasVeranda = true, .hasStonePaving = false, .hasWaterJar = false,
            .hasLamp = false, .hasBackFence = false, .bays = 3,
        };
        VillageKit_DrawHouse(&temple);
    }
    VillageKit_DrawStoneLantern((Vector3){cx - 12.0f, cy, cz - 26.0f});
    VillageKit_DrawStoneLantern((Vector3){cx + 12.0f, cy, cz - 26.0f});
}

static void DrawLamKinhInnerWall(void)
{
    // Vòng Thành Nội (inner citadel perimeter wall enclosing Chính Điện & Thái Miếu)
    const Color wallCol = {122, 92, 74, 255};
    const float x0 = 2905.0f, x1 = 3035.0f, z0 = 40.0f, z1 = 194.0f;
    const float y = 13.4f;
    // North rear wall
    FinishBox(TEX_STONE, 0.5f * (x0 + x1), y, z0, x1 - x0, 2.4f, 1.1f, wallCol, kStone);
    // West & East walls
    FinishBox(TEX_STONE, x0, y - 0.3f, 0.5f * (z0 + z1), 1.1f, 2.4f, z1 - z0, wallCol, kStone);
    FinishBox(TEX_STONE, x1, y - 0.3f, 0.5f * (z0 + z1), 1.1f, 2.4f, z1 - z0, wallCol, kStone);
    // South walls flanking Ngọ Môn
    FinishBox(TEX_STONE, 0.5f * (x0 + 2960.0f), y - 0.8f, z1, 2960.0f - x0, 2.2f, 1.1f, wallCol, kStone);
    FinishBox(TEX_STONE, 0.5f * (2980.0f + x1), y - 0.8f, z1, x1 - 2980.0f, 2.2f, 1.1f, wallCol, kStone);
}

static void DrawLamKinhVinhLang(void)
{
    // Vĩnh Lăng (tomb of Lê Thái Tổ) & Bia Vĩnh Lăng on the western hill terrace (2862, 165)
    const float vx = 2862.0f, vy = 16.2f, vz = 165.0f;
    const Color stone = {138, 136, 124, 255};
    const Color turf = {84, 108, 66, 255};
    VillageKit_DrawAncientPaving((Vector3){vx, vy, vz + 10.0f}, 0.0f, 12.0f, 14.0f, VK_PAVING_DINH_FLAGSTONE, 711u);
    // Square earthen tumulus (nấm mộ vuông) with stone retaining curb
    FinishBox(TEX_STONE, vx, vy, vz - 3.0f, 9.6f, 0.65f, 9.6f, stone, kStone);
    Box(vx, vy + 0.65f, vz - 3.0f, 8.2f, 1.25f, 8.2f, turf);
    // Flanking stone mandarin statues & beasts (quan hầu & thú đá)
    for (int side = -1; side <= 1; side += 2) {
        for (int row = 0; row < 2; ++row) {
            const float sx = vx + (float)side * 3.4f;
            const float sz = vz + 5.5f + (float)row * 3.8f;
            FinishBox(TEX_STONE, sx, vy, sz, 0.65f, 1.35f, 0.65f, stone, kStone);
            VillageBake_EmitSphereEx((Vector3){sx, vy + 1.55f, sz}, 0.24f, 6, 6, PhaseColor(stone));
        }
    }
    // Bia Vĩnh Lăng stele pavilion south-east of the tomb
    VillageKit_DrawPavilion((Vector3){vx + 11.0f, vy, vz + 12.0f}, 0.0f, 3.6f, 3.6f, true);
    FinishBox(TEX_STONE, vx + 11.0f, vy + 0.2f, vz + 12.0f, 1.4f, 2.2f, 0.45f, (Color){118, 118, 108, 255}, kStone);
}

static void DrawLamKinhTimberYard(void)
{
    // Sân Tập Phường Thợ (Bà Sương) & Bãi Gỗ (Ep 6 Sec 6 & Sec 8)
    const float yx = 3042.0f, yy = 12.2f, yz = 255.0f;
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
    {{{2822, 6, 232}, {2848, 22, 258}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)0, {0,0,0,0}},
    {{{2880, 8, 250}, {2934, 24, 286}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)1, {2899.0f, 14.2f, 259.5f, 2914.0f}},
    {{{2958, 6, 208}, {2982, 22, 240}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)2, {2967.2f, 13.5f, 237.4f, 2972.8f}},
    {{{2988, 8, 200}, {3004, 20, 216}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)3, {2992.4f, 13.6f, 204.4f, 2999.6f}},
    {{{2958, 8, 184}, {2982, 24, 204}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)4, {0,0,0,0}},
    {{{2940, 8, 148}, {3000, 24, 188}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)5, {2964.8f, 13.8f, 182.0f, 2975.2f}},
    {{{2946, 8, 90}, {2994, 28, 148}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)6, {0,0,0,0}},
    {{{2918, 10, 44}, {3022, 26, 90}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)7, {2958.0f, 15.8f, 62.0f, 2982.0f}},
    {{{2902, 8, 38}, {3038, 22, 198}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)8, {0,0,0,0}},
    {{{2848, 10, 150}, {2880, 26, 184}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)9, {0,0,0,0}},
    {{{3028, 8, 240}, {3058, 22, 270}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)10, {3043.2f, 13.3f, 250.5f, 3043.2f}},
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
    s_landmarks[LAM_KINH_GARDEN_BANYAN] = MapProp_BakeLandmarkTreeLods(Grounded(2944.0f, 182.0f), (MapLandmarkTreeConfig){
        .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.0f, .seed = 9187u,
        .barkStyle = MAP_BARK_MOSSY,
        .sampleGroundY = LamKinhGroundHeightCb,
    });
    // Sông Ngọc (E-W bow across south front) + Hồ Tây (western lake) + Giếng Cổ
    s_lamKinhRiverSurf = MapProp_CreateWaterPatch(
        (Vector3){2970.0f, LAM_KINH_RIVER_Y, 226.0f}, 180.0f, 18.0f,
        MapProp_DefaultPondWaterConfig((Vector3){2970.0f, LAM_KINH_RIVER_Y, 226.0f}, 90.0f, 9.0f, 9.2f, 8801u));
    s_lamKinhWestLakeSurf = MapProp_CreateWaterPatch(
        (Vector3){2877.0f, LAM_KINH_RIVER_Y, 224.0f}, 46.0f, 34.0f,
        MapProp_DefaultPondWaterConfig((Vector3){2877.0f, LAM_KINH_RIVER_Y, 224.0f}, 23.0f, 17.0f, 9.35f, 8803u));
    s_lamKinhWellSurf = MapProp_CreateWaterPatch(
        (Vector3){2996.0f, 12.25f, 208.0f}, 3.6f, 3.6f,
        MapProp_DefaultPondWaterConfig((Vector3){2996.0f, 12.25f, 208.0f}, 1.8f, 1.8f, 10.8f, 8807u));

    // Solid colliders
    AddSolid(2892.0f, 257.0f, 4.6f, 2.8f, 16.5f, false);  // Nhà Trọ Bà Đoan
    AddSolid(2914.0f, 257.5f, 4.2f, 2.7f, 16.5f, false);  // Tiệm Đồ Cổ Bác Ninh
    AddSolid(2914.0f, 276.5f, 4.2f, 2.7f, 16.5f, false);  // Xưởng Nhạc Cụ Bác Thuyên
    AddSolid(2996.0f, 205.9f, 2.4f, 0.35f, 13.4f, false); // Giếng Cổ north rim
    AddSolid(2996.0f, 210.1f, 2.4f, 0.35f, 13.4f, false); // Giếng Cổ south rim
    AddSolid(2964.8f, 194.0f, 2.6f, 5.5f, 18.0f, false);  // Ngọ Môn west wing
    AddSolid(2975.2f, 194.0f, 2.6f, 5.5f, 18.0f, false);  // Ngọ Môn east wing
    AddSolid(2944.0f, 182.0f, 1.0f, 1.0f, 20.0f, true);   // Cây đa ôm cây thị
    AddSolid(2948.0f, 168.0f, 2.6f, 12.0f, 17.0f, false); // Hữu Vu
    AddSolid(2992.0f, 168.0f, 2.6f, 12.0f, 17.0f, false); // Tả Vu
    AddSolid(2970.0f, 118.0f, 18.0f, 22.0f, 22.0f, false);// Chính Điện chữ Công
    AddSolid(2862.0f, 162.0f, 4.8f, 4.8f, 18.5f, false);  // Vĩnh Lăng
    AddSolid(3046.5f, 259.4f, 3.0f, 2.0f, 14.0f, false);  // Bãi gỗ phường thợ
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
    if (x >= 2860.0f && x <= 3080.0f && z >= 210.0f && z <= 246.0f) {
        if (fabsf(z - LamKinhSongNgocCenterZ(x)) <= 8.5f) {
            if (outSurfaceY) *outSurfaceY = LAM_KINH_RIVER_Y;
            if (outWaterDepth) *outWaterDepth = fmaxf(0.15f, LAM_KINH_RIVER_Y - BlendedHeight(x, z));
            return true;
        }
    }
    if (x >= 2854.0f && x <= 2900.0f && z >= 207.0f && z <= 241.0f) {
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
