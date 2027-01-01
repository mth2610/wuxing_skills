// Thành Lam Kinh — Historical & Archaeological South-North Axial Layout + Ch01 Ep06
// Constructed via maps/toolkit/map_imperial_kit.h & map_village_kit.h on Copernicus DEM.
//   +X = East, -X = West, +Z = South (Minh Đường / Sông Ngọc), -Z = North (Tựa Sơn / Núi Dầu)
// Included by maps/worlds/bai_dau/bai_dau.c.

#define LAM_KINH_RIVER_Y    11.40f
#define LAM_KINH_MAX_SOLIDS 640

static const Vector3 kWoodStart = {2829.5f, 15.8f, 244.5f}, kWoodEnd = {2840.5f, 15.8f, 255.5f};
static const Vector3 kWhiteCenter = {2970.0f, 12.8f, 225.0f};
static const float kWhiteLength = 26.0f, kWhiteWidth = 4.6f, kWhiteRise = 1.85f;
// Eastern timber footbridge over Sông Ngọc (WebGL waterfront wooden bridge).
static const Vector3 kEastBridgeStart = {3118.0f, 13.0f, 213.0f}, kEastBridgeEnd = {3118.0f, 13.0f, 245.0f};

static bool LamKinhCitadel_SampleBridge(float x, float z, Vector3 *position, Vector3 *normal)
{
    const MapBridge wood = MapBridge_Foot(kWoodStart, kWoodEnd, 3.8f, 0.45f);
    const MapBridge white = MapBridge_Arched(kWhiteCenter, 0.0f, kWhiteLength, kWhiteWidth,
                                             kWhiteRise, LAM_KINH_RIVER_Y);
    const MapBridge east = MapBridge_Foot(kEastBridgeStart, kEastBridgeEnd, 4.8f, 0.5f);
    return MapBridge_Sample(&wood, x, z, position, normal) ||
           MapBridge_Sample(&white, x, z, position, normal) ||
           MapBridge_Sample(&east, x, z, position, normal);
}

static VillageScene s_lamKinhScene;
static VillageScene s_lamKinhProxyScene;
static bool s_lamKinhProxyInit = false;
static MapWaterSurface s_lamKinhRiverSurf;
static MapWaterSurface s_woodCreekSurf;
static const float kCreekY = 15.05f;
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
    // One continuous court datum. Only the brick podium rises under the
    // palace. Blend to the rear shrine terrace in the clear strip between.
    const float rear = fmaxf(1.0f-Smooth(65,72,z),Smooth(23,31,fabsf(x-2970))*(1-Smooth(103,117,z)));
    const float pad = fmaxf(LamKinhRectMask(x,z,2885,3055,25,112,6),
                            LamKinhRectMask(x,z,2918,3022,90,211,8));
    y = Lerp(y, Lerp(12.8f,14.6f,rear),pad);
    // Outer-city quarters inside the La Thành rectangle (WebGL phường blocks),
    // kept clear of the court/shrine pads above. Later pads and the river
    // carve below still win inside their own story areas.
    y = Lerp(y, 13.6f, LamKinhRectMask(x, z, 2782.0f, 2878.0f, 14.0f, 128.0f, 8.0f));   // NW
    y = Lerp(y, 13.6f, LamKinhRectMask(x, z, 3062.0f, 3138.0f, 14.0f, 128.0f, 8.0f));   // NE
    y = Lerp(y, 13.2f, LamKinhRectMask(x, z, 2782.0f, 2892.0f, 248.0f, 338.0f, 8.0f));  // SW
    y = Lerp(y, 13.2f, LamKinhRectMask(x, z, 3048.0f, 3138.0f, 248.0f, 338.0f, 8.0f));  // SE
    // Vĩnh Lăng western hill terrace
    y = Lerp(y, 16.2f, LamKinhRectMask(x, z, 2844.0f, 2886.0f, 136.0f, 182.0f, 10.0f));
    // Sân Tập Phường Thợ, Lò Rèn, Bãi Gỗ & Nhà Bà Hến (east of Cầu Bạch)
    y = Lerp(y, 12.6f, LamKinhRectMask(x, z, 3022.0f, 3108.0f, 246.0f, 292.0f, 9.0f));
    // Sân Hội Phường Thợ (between approach and timber yard, south of Sông Ngọc)
    y = Lerp(y, 12.8f, LamKinhRectMask(x, z, 2982.0f, 3014.0f, 258.0f, 290.0f, 8.0f));
    // Xóm Nhuộm Chàm & Nhà Ông Hòe (south of Chợ Ngoài)
    y = Lerp(y, 13.4f, LamKinhRectMask(x, z, 2914.0f, 2964.0f, 294.0f, 328.0f, 8.0f));
    // Bến Hàng Lam Kinh (southwest edge of Chợ Ngoài)
    y = Lerp(y, 13.4f, LamKinhRectMask(x, z, 2856.0f, 2884.0f, 272.0f, 298.0f, 8.0f));
    // Sông Ngọc channel (now carved at crisp 2.5m patch resolution!)
    const float riverX = Smooth(2840.0f, 2862.0f, x) * (1.0f - Smooth(3118.0f, 3140.0f, x));
    const float riverDist = fabsf(z - LamKinhSongNgocCenterZ(x));
    y = Lerp(y, 9.10f, (1.0f - Smooth(11.0f, 21.0f, riverDist)) * riverX);
    // Hồ Tây (western lake feeding Sông Ngọc)
    // Keep the lake rim above its water plane. Only the eastern channel
    // opens onto Sông Ngọc, so the rectangular water mesh ends inside terrain.
    const float shore = LamKinhRectMask(x, z, 2848, 2904, 201, 247, 7);
    const float mouth = Smooth(2892, 2902, x) * (1.0f - Smooth(10, 14, riverDist));
    y = Lerp(y, fmaxf(y, 12.8f), shore * (1.0f - mouth));
    const float basin = LamKinhRectMask(x, z, 2855, 2898, 209, 239, 5);
    y = Lerp(y, 9.20f, fmaxf(basin, mouth * (1.0f - Smooth(2902, 2908, x))));
    // Keep two terrain rows level at each abutment. The riverbed is still
    // continuous beneath the deck, independent of the walking surface.
    const float bank = fabsf(z - kWhiteCenter.z);
    const float crossing = 1.0f - Smooth(5.0f, 10.0f, fabsf(x - kWhiteCenter.x));
    const float landing = Smooth(10.0f, 12.5f, bank) * (1.0f - Smooth(17.5f, 32.5f, bank));
    y = Lerp(y, LAM_KINH_RIVER_Y + 1.10f, crossing * landing);
    // Level landings for the eastern timber footbridge.
    y = Lerp(y, 13.0f, LamKinhRectMask(x, z, 3108, 3128, 202, 222, 5));
    y = Lerp(y, 13.0f, LamKinhRectMask(x, z, 3108, 3128, 236, 256, 5));
    y = Lerp(y, kWoodStart.y, LamKinhRectMask(x, z, 2824, 2846, 239, 261, 5));
    // Narrow irrigation channel perpendicular to the timber span.
    const float along = ((x - 2835.0f) - (z - 250.0f)) * 0.70710678f;
    const float across = ((x - 2835.0f) + (z - 250.0f)) * 0.70710678f;
    const float channel = (1.0f - Smooth(2.0f, 5.8f, fabsf(across))) *
                          (1.0f - Smooth(8.0f, 12.5f, fabsf(along)));
    y = Lerp(y, 14.05f, channel);
    // Grade the market street and the return to the south landing.
    const float street = LamKinhRectMask(x, z, 2880, 2980, 265, 287, 8);
    y = Lerp(y, 13.4f, street);
    const float approach = LamKinhRectMask(x, z, 2960, 2980, 246, 280, 6);
    y = Lerp(y, Lerp(12.5f, 13.4f, Smooth(242.5f, 270.0f, z)), approach);
    // Market street continues south from the Bạch bridge landing to the
    // south gate; the south-bank promenade carries the river piers.
    y = Lerp(y, 13.4f, LamKinhRectMask(x, z, 2956, 2984, 278, 344, 6));
    y = Lerp(y, 12.9f, LamKinhRectMask(x, z, 2862, 3132, 246, 260, 6));
    y = MapZoneData_ApplyHeightStamps(&s_lamKinhPatchData, x, z, y);
    return Lerp(demY, y, edgeMask);
}

// ============================================================================
// Outer city from the WebGL Lam Kinh reference (fictional La Thành ring,
// phường housing, market street, lầu chuông squares), adapted to the
// existing compressed south axis and kept inside the compiled zone bounds.
// Placement tables below are shared by the bake callbacks and the solid
// colliders, so the two can never drift apart. Pure math only: the court
// harness in maps/tests/test_lam_kinh_route.py compiles this section.
// ============================================================================
static unsigned LamKinhHash(unsigned v)
{
    v *= 2654435761u; v ^= v >> 13; v *= 2246822519u; return v ^ (v >> 16);
}
static float LamKinhHash01(unsigned v) { return (float)(LamKinhHash(v) & 1023u) / 1024.0f; }

// Outer wall runs {x0,z0,x1,z1}; gaps face the four gates below.
static const float kLamKinhWallRuns[][4] = {
    {2768, 342, 2961, 342}, {2979, 342, 3142, 342},   // south, gap at axis street
    {2768,   8, 2961,   8}, {2979,   8, 3142,   8},   // north
    {2768,   8, 2768, 170}, {2768, 190, 2768, 342},   // west, gap on the approach road
    {3142,   8, 3142, 165}, {3142, 185, 3142, 342},   // east
};
// {x, z, yawDeg} in the ImperialKit convention (front faces local +Z).
static const float kLamKinhGates[][3] = {
    {2970, 342, 0}, {2970, 8, 180}, {2768, 180, 90}, {3142, 175, -90},
};
// Watchtowers on the outer wall curtain.
static const float kLamKinhTowers[][2] = {
    {2790, 342}, {2850, 342}, {2910, 342}, {3030, 342}, {3090, 342}, {3140, 342},
    {2790,   8}, {2850,   8}, {2910,   8}, {3030,   8}, {3090,   8}, {3140,   8},
    {2768,  60}, {2768, 120}, {2768, 240}, {2768, 300},
    {3142,  60}, {3142, 120}, {3142, 240}, {3142, 300},
};
// Five-tier lầu chuông squares: NW, NE, SW, SE.
static const float kLamKinhPagodas[][2] = {
    {2820, 45}, {3120, 45}, {2820, 315}, {3120, 315},
};
// Banner poles {x, z, height, clothDir} lining the processional street.
static const float kLamKinhBanners[][4] = {
    {2956, 252, 7.0f,  1}, {2984, 274, 7.0f, -1}, {2956, 298, 7.0f,  1}, {2984, 322, 7.0f, -1},
    {2958, 334, 8.0f,  1}, {2982, 334, 8.0f, -1},                        // inside south gate
    {2958,  16, 8.0f,  1}, {2982,  16, 8.0f, -1},                        // inside north gate
    {2778, 167, 8.0f,  1}, {2778, 193, 8.0f,  1},                        // west gate (road)
    {3132, 162, 8.0f, -1}, {3132, 188, 8.0f, -1},                        // east gate
    {2946, 132, 7.5f,  1}, {2994, 132, 7.5f, -1},                        // palace court
    {2946, 168, 7.5f,  1}, {2994, 168, 7.5f, -1},
    {2956, 204, 6.5f,  1}, {2984, 204, 6.5f, -1},                        // Nghi Môn approach
    {2956, 218, 6.5f,  1}, {2984, 218, 6.5f, -1},
    {2954, 244, 6.5f,  1}, {2986, 244, 6.5f, -1},                        // south bridge landing
};
// Sacred enclosure trees between the galleries and the inner walls,
// plus the strip behind the nine shrines.
static const float kLamKinhEnclosureTrees[][2] = {
    {2912, 104}, {2912, 128}, {2912, 152}, {2912, 176},
    {3028, 104}, {3028, 128}, {3028, 152}, {3028, 176},
    {2936,  14}, {3004,  14}, {2908,  20}, {3032,  20},
};
// Market stalls flanking the south axis street {x, z}.
static const float kLamKinhStreetStalls[][2] = {
    {2961.5f, 254}, {2978.5f, 254}, {2961.5f, 267}, {2978.5f, 267},
    {2961.5f, 280}, {2978.5f, 280}, {2961.5f, 293}, {2978.5f, 293},
    {2961.5f, 306}, {2978.5f, 306}, {2961.5f, 319}, {2978.5f, 319},
    {2961.5f, 332}, {2978.5f, 332},
};

typedef struct { float x, z, yaw, w, d, h; int roof, wall; } LamKinhHouse;

static float LamKinhPointSegDist(float px, float pz, float ax, float az, float bx, float bz)
{
    const float dx = bx - ax, dz = bz - az;
    const float len2 = dx * dx + dz * dz;
    float t = len2 > 0.0f ? ((px - ax) * dx + (pz - az) * dz) / len2 : 0.0f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const float ex = px - (ax + dx * t), ez = pz - (az + dz * t);
    return sqrtf(ex * ex + ez * ez);
}

static bool LamKinhOuterHouseExcluded(float x, float z)
{
    for (size_t i = 0; i < sizeof(kLamKinhPagodas) / sizeof(kLamKinhPagodas[0]); ++i) {
        const float dx = x - kLamKinhPagodas[i][0], dz = z - kLamKinhPagodas[i][1];
        if (dx * dx + dz * dz < 30.0f * 30.0f) return true;
    }
    // Approach road corridor (west hamlet road -> wood bridge -> market).
    if (LamKinhPointSegDist(x, z, 2790, 180, 2829.5f, 244.5f) < 8.0f) return true;
    if (LamKinhPointSegDist(x, z, 2840.5f, 255.5f, 2970, 276) < 8.0f) return true;
    // Woodland creek diagonal channel.
    const float along = ((x - 2835.0f) - (z - 250.0f)) * 0.70710678f;
    const float across = ((x - 2835.0f) + (z - 250.0f)) * 0.70710678f;
    if (fabsf(across) < 8.0f && fabsf(along) < 16.0f) return true;
    // Eastern footbridge landings.
    if (fabsf(x - 3118.0f) < 11.0f && z > 194.0f && z < 264.0f) return true;
    // Sông Ngọc channel and banks.
    if (fabsf(z - LamKinhSongNgocCenterZ(x)) < 24.0f) return true;
    // Story areas that keep their authored layouts.
    if (x > 2818.0f && x < 2852.0f && z > 232.0f && z < 268.0f) return true;  // wood bridge
    if (x > 2840.0f && x < 2890.0f && z > 132.0f && z < 186.0f) return true;  // Vĩnh Lăng pad
    if (x > 2844.0f && x < 2908.0f && z > 197.0f && z < 251.0f) return true;  // Hồ Tây
    if (x > 2850.0f && x < 2892.0f && z > 266.0f && z < 304.0f) return true;  // cargo wharf
    if (x > 3062.0f && x < 3104.0f && z > 228.0f && z < 252.0f) return true;  // kapok pier
    return false;
}

// The idx-th outer-city house, or false past the end. Deterministic grid
// per quarter with seeded jitter/skips, mirroring the WebGL phường blocks.
static bool LamKinhOuterHouse(int idx, LamKinhHouse *out)
{
    static const float kBlocks[][5] = {  // minX, minZ, maxX, maxZ, face yaw
        {2792,  20, 2878, 120,  90},   // NW
        {3068,  20, 3132, 120, -90},   // NE
        {2792, 140, 2840, 232,  90},   // west strip (road / Vĩnh Lăng / lake)
        {3104, 140, 3132, 232, -90},   // east strip
        {2792, 256, 2884, 332,  90},   // SW
        {3058, 300, 3132, 332, -90},   // SE (below the timber yard)
    };
    int seen = 0;
    for (size_t b = 0; b < sizeof(kBlocks) / sizeof(kBlocks[0]); ++b) {
        int col = 0, row = 0;
        for (float gx = kBlocks[b][0]; gx <= kBlocks[b][2]; gx += 14.0f, ++col) {
            row = 0;
            for (float gz = kBlocks[b][1]; gz <= kBlocks[b][3]; gz += 13.0f, ++row) {
                const unsigned seed = (unsigned)(b * 100003u + (unsigned)col * 131u + (unsigned)row * 17u);
                if (LamKinhHash01(seed + 13u) < 0.12f) continue;  // empty lot
                const float x = gx + (LamKinhHash01(seed) - 0.5f) * 4.0f;
                const float z = gz + (LamKinhHash01(seed + 7u) - 0.5f) * 4.0f;
                if (LamKinhOuterHouseExcluded(x, z)) continue;
                if (seen++ != idx) continue;
                *out = (LamKinhHouse){
                    .x = x, .z = z, .yaw = kBlocks[b][4],
                    .w = 9.2f + 2.2f * LamKinhHash01(seed + 21u),
                    .d = 7.0f + 1.5f * LamKinhHash01(seed + 22u),
                    .h = 2.4f + 0.5f * LamKinhHash01(seed + 23u) +
                         (LamKinhHash01(seed + 23u) > 0.82f ? 0.7f : 0.0f),
                    .roof = (int)(LamKinhHash(seed + 24u) % 4u),
                    .wall = (int)(LamKinhHash(seed + 25u) % 2u),
                };
                return true;
            }
        }
    }
    return false;
}

static void DrawLamKinhWoodBridge(void)
{
    // Cầu Gỗ & biển Lam Sơn lộ (Ep 6 Sec 0)
    const Vector3 g = Vector3Lerp(kWoodStart, kWoodEnd, 0.5f);
    VillageKit_DrawFootbridge(kWoodStart, kWoodEnd, 3.8f, 0.45f);
    for (int i = -1; i <= 1; ++i) {
        const Vector3 mid = Vector3Lerp(kWoodStart, kWoodEnd, 0.5f + i * 0.28f);
        for (int side = -1; side <= 1; side += 2) {
            const float x = mid.x + side * 1.16f, z = mid.z - side * 1.16f;
            Post((Vector3){x, 13.85f, z}, (Vector3){x, GetGroundHeightLamKinhMap(x,z) - 0.1f, z},
                 0.14f, 0.12f, kWood);
        }
    }
    Post((Vector3){g.x - 7.0f, g.y, g.z - 2.4f}, (Vector3){g.x - 7.0f, g.y + 2.35f, g.z - 2.4f}, 0.08f, 0.07f, kWood);
    FinishBox(TEX_PLANK, g.x - 7.0f, g.y + 1.85f, g.z - 2.4f, 0.95f, 0.42f, 0.10f, (Color){168, 132, 86, 255}, kWoodCut);
    VillageKit_DrawMarketStall((Vector3){g.x - 10.0f, g.y, g.z - 3.0f}, 45.0f, 401u);
    VillageKit_DrawStoneLantern((Vector3){g.x + 7.0f, g.y, g.z + 2.8f});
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
    VillageKit_DrawInstrumentRack((Vector3){2917.2f, y, 281.2f}, 180.0f);
}

static void DrawLamKinhWhiteBridge(void)
{
    // Cầu Bạch (Tiên Loan Kiều) arched covered bridge + kè đá bờ Sông Ngọc
    ImperialKit_DrawArchedBridge(kWhiteCenter, 0.0f, kWhiteLength, kWhiteWidth, kWhiteRise, LAM_KINH_RIVER_Y);
    // Stone embankments (kè đá xanh) lining both banks of Sông Ngọc deep into the riverbed
    ImperialKit_DrawStoneEmbankment((Vector3){2906.0f, 0.0f, 212.5f}, (Vector3){2966.5f, 0.0f, 212.5f}, 12.85f, 9.0f);
    ImperialKit_DrawStoneEmbankment((Vector3){2973.5f, 0.0f, 212.5f}, (Vector3){3034.0f, 0.0f, 212.5f}, 12.85f, 9.0f);
    ImperialKit_DrawStoneEmbankment((Vector3){2906.0f, 0.0f, 237.5f}, (Vector3){2966.5f, 0.0f, 237.5f}, 12.85f, 9.0f);
    ImperialKit_DrawStoneEmbankment((Vector3){2973.5f, 0.0f, 237.5f}, (Vector3){3034.0f, 0.0f, 237.5f}, 12.85f, 9.0f);
}

// Baked lotus pads: DrawLotusCluster skips baked groups, so emit flat
// discs directly (WebGL giếng sen leaves/flowers).
static void DrawLamKinhLotusPads(Vector3 waterCenter, float radius, int count, unsigned seed)
{
    for (int i = 0; i < count; ++i) {
        const unsigned s = seed + (unsigned)i * 67u;
        const float ang = LamKinhHash01(s) * 6.2831853f;
        const float dist = sqrtf(LamKinhHash01(s + 113u)) * radius;
        const float x = waterCenter.x + cosf(ang) * dist;
        const float z = waterCenter.z + sinf(ang) * dist;
        const float padR = 0.22f + 0.16f * LamKinhHash01(s + 29u);
        const Color padCol = (i % 2 == 0) ? (Color){52, 108, 56, 255} : (Color){68, 124, 62, 255};
        VillageBake_EmitCylinder((Vector3){x, waterCenter.y + 0.02f, z}, padR, padR, 0.03f, 10,
                                 PhaseColor(padCol));
        if (i % 5 == 0)
            VillageBake_EmitSphereEx((Vector3){x + 0.12f, waterCenter.y + 0.1f, z + 0.08f}, 0.09f, 6, 8,
                                     PhaseColor((Color){232, 130, 150, 255}));
    }
}

static void DrawLamKinhAncientWell(void)
{
    ImperialKit_DrawAncientWell((Vector3){2998.0f, 12.8f, 200.0f}, 0.0f);
    DrawLamKinhLotusPads((Vector3){2998.0f, 13.05f, 200.0f}, 1.8f, 9, 777u);
}

static void DrawLamKinhNgoMon(void)
{
    ImperialKit_DrawNgoMonGate((Vector3){2970.0f, 12.8f, 186.0f}, 0.0f);
}

static const Vector3 kPalace = {2970,12.8f,97};
static const Vector3 kCourt = {2970,12.8f,150.25f};
static const float kGalleryOffset = 34.25f;

static void DrawLamKinhGallery(void *ctx)
{
    const int side = (int)(intptr_t)ctx;
    Vector3 center = kCourt;
    center.x += side*kGalleryOffset;
    ImperialKit_DrawCorridorHall(center,-90.0f*side,47,10);
}

static void DrawLamKinhSanRongAndTree(void)
{
    const float cx = kCourt.x, cy = kCourt.y;
    VillageKit_DrawAncientPaving(kCourt,0,58.5f,60.5f,VK_PAVING_FIRED_SQUARE,621u);
    // A change of bond and a pair of stone fillets mark the processional
    // route. Keep them nearly flush so the court stays traversable.
    VillageKit_DrawAncientPaving((Vector3){cx,cy+0.018f,152.35f},0,4.0f,56.3f,
                                 VK_PAVING_FIRED_DIAGONAL,712u);
    for (int side = -1; side <= 1; side += 2)
        FinishBox(TEX_STONE,cx+side*2.12f,cy+0.05f,152.35f,0.24f,0.033f,56.3f,
                  (Color){187,184,165,255},kStone);
    // Pale stone edging and paired shallow drainage runs frame the brick court.
    for (int side = -1; side <= 1; side += 2) {
        const float x = cx + side*28.75f;
        FinishBox(TEX_STONE,x,cy+0.04f,kCourt.z,0.75f,0.031f,60.5f,(Color){92,91,80,255},kStone);
        for (int edge = -1; edge <= 1; edge += 2)
            FinishBox(TEX_STONE,x+edge*0.27f,cy+0.055f,kCourt.z,0.23f,0.062f,60.5f,
                      (Color){177,174,154,255},kStone);
        for (int j = 0; j < 3; ++j)
            VillageKit_DrawStoneLantern((Vector3){cx+side*25.5f,cy+0.052f,129+j*18.0f});
    }
    // Bronze tripod pair flanking the palace stair foot (WebGL đỉnh đồng).
    ImperialKit_DrawBronzeTripod(Grounded(2958.0f, 132.0f));
    ImperialKit_DrawBronzeTripod(Grounded(2982.0f, 132.0f));
    // Leave the old garden and central quest approach open.
    const float gx = 2944.0f, gz = 174.0f;
    Post((Vector3){gx+0.42f,cy-0.1f,gz+0.28f},
         (Vector3){gx+0.10f,cy+4.0f,gz+0.06f},0.28f,0.18f,(Color){78,56,42,255});
    FinishBox(TEX_EARTH,gx,cy+0.045f,gz,3.9f,0.04f,3.9f,(Color){128,122,85,255},kStone);
    for (int side = -1; side <= 1; side += 2) {
        FinishBox(TEX_STONE,gx+side*2,cy,gz,0.19f,0.24f,4.2f,(Color){151,147,128,255},kStone);
        FinishBox(TEX_STONE,gx,cy,gz+side*2,3.8f,0.24f,0.19f,(Color){151,147,128,255},kStone);
    }
}

static void DrawLamKinhPalace(void)
{
    ImperialKit_DrawChinhDienLamKinh(kPalace,0,true);
}

// Fitted arc, not surveyed coordinates. Each local +Z faces the common
// center. The inner eave spacing leaves the nine roofs independent.
static Vector3 ThaiMieuLocation(int i, float *yawDeg)
{
    const float angle = (i-4)*0.305f;
    *yawDeg = -angle*RAD2DEG;
    return Grounded(2970+64.5f*sinf(angle),110.5f-64.5f*cosf(angle));
}

static void DrawLamKinhShrines(void *ctx)
{
    const int start = (int)(intptr_t)ctx;
    for (int i = start; i < start+3; ++i) {
        float yaw;
        const Vector3 pos = ThaiMieuLocation(i,&yaw);
        ImperialKit_DrawThaiMieuHall(pos,yaw);
    }
}

static void DrawLamKinhThaiMieu(void)
{
    DrawLamKinhShrines((void *)(intptr_t)3);
    ImperialKit_DrawBronzeTripod(Grounded(2970,60));
    VillageKit_DrawStoneLantern(Grounded(2958,58));
    VillageKit_DrawStoneLantern(Grounded(2982,58));
}

static const struct {
    Vector3 start, end;
    float height;
    bool crenellated;
} kInnerWalls[] = {
    {{2894,0,34},  {3046,0,34},  2.5f, false},
    {{2894,0,34},  {2894,0,186}, 3.0f, false},
    {{3046,0,34},  {3046,0,186}, 3.0f, false},
    {{2894,0,186}, {2963,0,186}, 2.8f, false},
    {{2977,0,186}, {3046,0,186}, 2.8f, false},
};

static void DrawLamKinhInnerWall(void)
{
    for (size_t i = 0; i < sizeof(kInnerWalls) / sizeof(kInnerWalls[0]); ++i)
        ImperialKit_DrawCitadelWallGrounded(kInnerWalls[i].start, kInnerWalls[i].end,
            kInnerWalls[i].height, kInnerWalls[i].crenellated, LamKinhGroundHeightCb, NULL);
}

static void DrawLamKinhVinhLang(void)
{
    ImperialKit_DrawVinhLang((Vector3){2862.0f, 16.2f, 158.0f}, 0.0f);
}

static void DrawLamKinhTimberYard(void)
{
    // Sân Tập Phường Thợ (Bà Sương), Lò Rèn (Bác Dần) & Bãi Gỗ
    const float yx = 3042.0f, yy = 12.6f, yz = 264.0f;
    VillageKit_DrawPavilion((Vector3){yx - 6.5f, yy, yz - 5.5f}, 0.0f, 3.2f, 3.2f, true);
    VillageKit_DrawTrainingRack((Vector3){yx - 7.5f, yy, yz + 1.5f}, 90.0f);
    VillageKit_DrawTimberStack((Vector3){yx + 4.8f, yy, yz + 4.8f}, 0.0f, 3, 911u);
    VillageKit_DrawSmithyForge((Vector3){3057.0f, yy, 255.5f}, 0.0f, true);
    VillageKit_DrawOxCart((Vector3){yx - 4.0f, yy, yz + 6.8f}, 35.0f, true);
    VillageKit_DrawStoneLantern((Vector3){yx + 1.2f, yy, yz - 4.5f});
}

static void DrawLamKinhFestivalYard(void)
{
    // Sân Hội Phường Thợ (H11-H12)
    const float y = 12.8f;
    VillageKit_DrawAncientPaving((Vector3){2996.0f, y, 272.0f}, 0.0f, 22.0f, 20.0f, VK_PAVING_COURTYARD_BRICK, 731u);
    VillageKit_DrawInstrumentRack((Vector3){2996.0f, y, 279.8f}, 180.0f);
    VillageKit_DrawPavilion((Vector3){2987.5f, y, 277.5f}, 90.0f, 2.4f, 2.6f, true);
    VillageKit_DrawStoneLantern((Vector3){2986.5f, y, 263.5f});
    VillageKit_DrawStoneLantern((Vector3){3005.5f, y, 263.5f});
}

static void DrawLamKinhIndigoLane(void)
{
    // Xóm Nhuộm Chàm & Nhà Ông Hòe (H10, H14 — "Qua những mái nhà màu chàm")
    const float y = 13.4f;
    VillageKit_DrawAncientPaving((Vector3){2940.0f, y, 310.0f}, 0.0f, 28.0f, 24.0f, VK_PAVING_COURTYARD_BRICK, 811u);
    ImperialKit_DrawWardArchway((Vector3){2940.0f, y, 297.5f}, 0.0f, 4.8f);
    const VillageHouseSpec hoeHouse = {
        .origin = {2922.0f, y, 310.0f}, .yawDeg = 90.0f,
        .width = 7.4f, .depth = 5.2f, .wallHeight = 2.45f,
        .roofStyle = VK_ROOF_INDIGO_TILE, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasStonePaving = false,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    };
    const VillageHouseSpec dyeShopEast = {
        .origin = {2954.0f, y, 310.0f}, .yawDeg = -90.0f,
        .width = 8.4f, .depth = 5.2f, .wallHeight = 2.50f,
        .roofStyle = VK_ROOF_INDIGO_TILE, .wallStyle = VK_WALL_TIMBER,
        .hasVeranda = true, .hasStonePaving = false,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    };
    VillageKit_DrawHouse(&hoeHouse);
    VillageKit_DrawHouse(&dyeShopEast);
    VillageKit_DrawIndigoDyeRack((Vector3){2932.5f, y, 304.0f}, 90.0f, 821u);
    VillageKit_DrawIndigoDyeRack((Vector3){2932.5f, y, 316.0f}, 90.0f, 823u);
    VillageKit_DrawIndigoDyeRack((Vector3){2946.5f, y, 304.0f}, 90.0f, 827u);
    VillageKit_DrawIndigoDyeRack((Vector3){2946.5f, y, 316.0f}, 90.0f, 829u);
    VillageKit_DrawDyeVatCluster((Vector3){2945.5f, y, 310.0f}, -90.0f, 839u);
    VillageKit_DrawStoneLantern((Vector3){2936.5f, y, 301.5f});
    VillageKit_DrawStoneLantern((Vector3){2943.5f, y, 319.5f});
}

static void DrawLamKinhKapokWharf(void)
{
    // Bến Cây Gạo & Nhà Bà Hến (H13-H14)
    const float y = 12.6f;
    VillageKit_DrawRiverPier((Vector3){3070.0f, y, 239.0f}, 180.0f, 7.5f, LAM_KINH_RIVER_Y, true);
    VillageKit_DrawAncientPaving((Vector3){3070.0f, y, 245.5f}, 0.0f, 8.0f, 7.0f, VK_PAVING_DINH_FLAGSTONE, 907u);
    const VillageHouseSpec henHouse = {
        .origin = {3098.0f, y, 260.0f}, .yawDeg = -90.0f,
        .width = 7.6f, .depth = 5.2f, .wallHeight = 2.35f,
        .roofStyle = VK_ROOF_THATCH, .wallStyle = VK_WALL_WATTLE,
        .hasVeranda = true, .hasKitchenAnnex = false, .hasStonePaving = true,
        .hasWaterJar = true, .hasLamp = true, .hasBackFence = true, .bays = 3,
    };
    VillageKit_DrawHouse(&henHouse);
    VillageKit_DrawFishingNetRack((Vector3){3084.0f, y, 253.5f}, 20.0f, 929u);
    VillageKit_DrawGourdTrellis((Vector3){3087.0f, y, 266.0f}, 0.0f, 5.2f, 4.6f, 2.2f, 937u);
    VillageKit_DrawStoneLantern((Vector3){3073.5f, y, 243.0f});
}

static void DrawLamKinhCargoWharf(void)
{
    // Bến Hàng Lam Kinh (H14 — Cẩn & đầu mối Cổ Loa)
    const float y = 13.4f;
    VillageKit_DrawAncientPaving((Vector3){2870.0f, y, 286.5f}, 0.0f, 18.0f, 14.0f, VK_PAVING_COURTYARD_BRICK, 953u);
    ImperialKit_DrawCargoHall((Vector3){2870.0f, y, 278.5f}, 0.0f, 11.4f, 6.6f);
    VillageKit_DrawOxCart((Vector3){2862.5f, y, 290.5f}, -25.0f, true);
    VillageKit_DrawTimberStack((Vector3){2878.5f, y, 291.5f}, 90.0f, 2, 967u);
    VillageKit_DrawStoneLantern((Vector3){2864.5f, y, 284.0f});
    VillageKit_DrawStoneLantern((Vector3){2875.5f, y, 284.0f});
}

// --- Outer city (WebGL La Thành ring, lầu chuông, phường, south bank) ---

static void DrawLamKinhBannerAt(float x, float z, float h, float dir)
{
    const Vector3 g = Grounded(x, z);
    const Color gold = {216, 164, 90, 255};
    FinishBox(TEX_STONE, x, g.y - 0.15f, z, 0.8f, 0.5f, 0.8f, (Color){150, 146, 130, 255}, kStone);
    Post((Vector3){x, g.y + 0.3f, z}, (Vector3){x, g.y + h, z}, 0.09f, 0.05f, kWood);
    Post((Vector3){x, g.y + h - 0.25f, z}, (Vector3){x + dir * 2.4f, g.y + h - 0.25f, z},
         0.04f, 0.04f, kWood);
    FinishBox(TEX_MAT, x + dir * 1.25f, g.y + h - 2.75f, z, 2.2f, 2.5f, 0.07f,
              (Color){201, 35, 15, 255}, (Color){201, 35, 15, 255});
    FinishBox(TEX_MAT, x + dir * 1.25f, g.y + h - 0.34f, z, 2.2f, 0.18f, 0.09f, gold, gold);
    VillageBake_EmitSphereEx((Vector3){x, g.y + h + 0.12f, z}, 0.13f, 6, 8, PhaseColor(gold));
}

static void DrawLamKinhWatchTower(float x, float z)
{
    const Vector3 g = Grounded(x, z);
    FinishBox(TEX_STONE, x, g.y - 0.4f, z, 10.0f, 8.4f, 9.7f, (Color){155, 150, 132, 255}, kStone);
    FinishBox(TEX_STONE, x, g.y + 7.9f, z, 10.7f, 0.45f, 10.5f, (Color){187, 184, 165, 255}, kStone);
    FinishBox(TEX_PLANK, x, g.y + 8.35f, z, 6.5f, 3.1f, 6.4f, (Color){120, 84, 58, 255}, kWood);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2)
            Post((Vector3){x + sx * 3.1f, g.y + 8.35f, z + sz * 3.0f},
                 (Vector3){x + sx * 3.1f, g.y + 11.8f, z + sz * 3.0f},
                 0.17f, 0.15f, (Color){141, 43, 24, 255});
    ImperialKit_DrawImperialRoof((Vector3){x, g.y + 11.6f, z}, 0.0f, 13.2f, 12.2f, 3.9f, false, true);
    VillageKit_DrawStoneLantern(Grounded(x + 5.8f, z + 5.4f));
}

static void DrawLamKinhOuterWall(void)
{
    for (size_t i = 0; i < sizeof(kLamKinhWallRuns) / sizeof(kLamKinhWallRuns[0]); ++i) {
        const float *r = kLamKinhWallRuns[i];
        const float len = hypotf(r[2] - r[0], r[3] - r[1]);
        const int n = (int)ceilf(len / 56.0f);
        for (int j = 0; j < n; ++j) {
            const Vector3 a = {Lerp(r[0], r[2], (float)j / n), 0.0f, Lerp(r[1], r[3], (float)j / n)};
            const Vector3 b = {Lerp(r[0], r[2], (float)(j + 1) / n), 0.0f, Lerp(r[1], r[3], (float)(j + 1) / n)};
            ImperialKit_DrawCitadelWallGrounded(a, b, 4.6f, false, LamKinhGroundHeightCb, NULL);
        }
    }
    for (size_t i = 0; i < sizeof(kLamKinhGates) / sizeof(kLamKinhGates[0]); ++i)
        ImperialKit_DrawNgoMonGate(Grounded(kLamKinhGates[i][0], kLamKinhGates[i][1]), kLamKinhGates[i][2]);
    for (size_t i = 0; i < sizeof(kLamKinhTowers) / sizeof(kLamKinhTowers[0]); ++i)
        DrawLamKinhWatchTower(kLamKinhTowers[i][0], kLamKinhTowers[i][1]);
    for (size_t i = 0; i < sizeof(kLamKinhBanners) / sizeof(kLamKinhBanners[0]); ++i)
        DrawLamKinhBannerAt(kLamKinhBanners[i][0], kLamKinhBanners[i][1],
                            kLamKinhBanners[i][2], kLamKinhBanners[i][3]);
    for (size_t i = 0; i < sizeof(kLamKinhEnclosureTrees) / sizeof(kLamKinhEnclosureTrees[0]); ++i) {
        const float x = kLamKinhEnclosureTrees[i][0], z = kLamKinhEnclosureTrees[i][1];
        ImperialKit_DrawSacredTree(Grounded(x, z), 1.05f, 9100u + (unsigned)i * 131u);
    }
}

static void DrawLamKinhPagodaSquare(float cx, float cz, unsigned seed)
{
    const Vector3 g = Grounded(cx, cz);
    const Color gold = {216, 164, 90, 255};
    const Color bronze = {152, 100, 43, 255};
    VillageKit_DrawAncientPaving((Vector3){cx, g.y + 0.02f, cz}, 0.0f, 42.0f, 34.0f,
                                 VK_PAVING_COURTYARD_BRICK, seed);
    FinishBox(TEX_STONE, cx, g.y - 0.25f, cz, 19.9f, 1.15f, 19.9f, (Color){155, 150, 132, 255}, kStone);
    for (int j = 0; j < 5; ++j) {
        const float w = 15.0f - (float)j * 2.29f;
        const float y = g.y + 0.9f + (float)j * 5.05f;
        FinishBox(TEX_PLANK, cx, y, cz, w - 1.7f, 4.05f, w - 1.7f, (Color){120, 84, 58, 255}, kWood);
        ImperialKit_DrawImperialRoof((Vector3){cx, y + 4.0f, cz}, 0.0f, w + 3.2f, w + 3.2f, 3.9f, false, true);
    }
    VillageBake_EmitCylinder((Vector3){cx, g.y + 28.4f, cz}, 0.03f, 0.24f, 3.2f, 8, PhaseColor(gold));
    for (int k = 0; k < 4; ++k) {
        const float r = 0.62f - (float)k * 0.12f;
        VillageBake_EmitCylinder((Vector3){cx, g.y + 28.7f + (float)k * 0.62f, cz},
                                 r, r, 0.22f, 10, PhaseColor(bronze));
    }
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) {
            VillageKit_DrawStoneLantern(Grounded(cx + sx * 15.0f, cz + sz * 11.0f));
            ImperialKit_DrawSacredTree(Grounded(cx + sx * 18.5f, cz + sz * 13.5f), 1.05f,
                                       seed + (unsigned)(sx * 7 + sz * 13 + 40));
        }
}

static void DrawLamKinhPagodas(int west)
{
    for (size_t i = 0; i < sizeof(kLamKinhPagodas) / sizeof(kLamKinhPagodas[0]); ++i) {
        const float cx = kLamKinhPagodas[i][0];
        if (west != (cx < 2970.0f)) continue;
        DrawLamKinhPagodaSquare(cx, kLamKinhPagodas[i][1], 5000u + (unsigned)i * 977u);
    }
}

static void DrawLamKinhPhuongHouses(int west)
{
    for (int i = 0;; ++i) {
        LamKinhHouse h;
        if (!LamKinhOuterHouse(i, &h)) break;
        if (west != (h.x < 2970.0f)) continue;
        const unsigned seed = (unsigned)(h.x * 13.0f + h.z * 7.0f);
        const VillageHouseSpec spec = {
            .origin = Grounded(h.x, h.z), .yawDeg = h.yaw,
            .width = h.w, .depth = h.d, .wallHeight = h.h,
            .roofStyle = (VillageKitRoofStyle)h.roof,
            .wallStyle = (VillageKitWallStyle)h.wall,
            .hasVeranda = LamKinhHash01(seed) > 0.2f,
            .hasKitchenAnnex = LamKinhHash01(seed + 5u) > 0.6f,
            .hasStonePaving = true,
            .hasWaterJar = LamKinhHash01(seed + 9u) > 0.45f,
            .hasLamp = true,
            .hasBackFence = LamKinhHash01(seed + 11u) > 0.55f,
            .bays = 3,
        };
        VillageKit_DrawHouse(&spec);
    }
}

static void DrawLamKinhSouthBank(void)
{
    const Vector3 sg = Grounded(2970.0f, 310.0f);
    VillageKit_DrawAncientPaving((Vector3){2970.0f, sg.y + 0.02f, 308.0f}, 0.0f, 24.0f, 72.0f,
                                 VK_PAVING_COURTYARD_BRICK, 991u);
    for (size_t i = 0; i < sizeof(kLamKinhStreetStalls) / sizeof(kLamKinhStreetStalls[0]); ++i) {
        const float x = kLamKinhStreetStalls[i][0], z = kLamKinhStreetStalls[i][1];
        VillageKit_DrawMarketStall(Grounded(x, z), x < 2970.0f ? 90.0f : -90.0f, 300 + (int)i * 7);
    }
    for (int k = 0; k < 8; ++k) {
        const float z = 250.0f + (float)k * 12.0f;
        VillageKit_DrawStoneLantern(Grounded(2958.0f, z));
        VillageKit_DrawStoneLantern(Grounded(2982.0f, z));
    }
    for (int side = -1; side <= 1; side += 2) {
        for (int j = 0; j < 6; ++j) {
            const float x = 2970.0f + (float)side * (36.0f + (float)j * 16.5f);
            const float z = LamKinhSongNgocCenterZ(x) + 20.0f;  // land end on the promenade pad
            VillageKit_DrawRiverPier(Grounded(x, z), 180.0f, 7.5f, LAM_KINH_RIVER_Y, true);
            VillageKit_DrawWaterJar(Grounded(x + 1.6f, z + 2.5f), 0.5f);
        }
    }
    static const float kBarges[][2] = {{2906, 1}, {3038, -1}, {3096, 2}};
    for (size_t i = 0; i < sizeof(kBarges) / sizeof(kBarges[0]); ++i) {
        const float x = kBarges[i][0];
        VillageKit_DrawWoodenBarge((Vector3){x, LAM_KINH_RIVER_Y, LamKinhSongNgocCenterZ(x) + kBarges[i][1]},
                                   90.0f, 11.0f, 3.0f, LAM_KINH_RIVER_Y, i % 2 == 0, 6600u + (unsigned)i * 31u);
    }
    VillageKit_DrawFootbridge(kEastBridgeStart, kEastBridgeEnd, 4.8f, 0.5f);
    for (int bank = -1; bank <= 1; bank += 2) {
        for (float x0 = 3034.0f; x0 < 3110.0f; x0 += 38.0f) {
            const float x1 = fminf(x0 + 38.0f, 3110.0f);
            ImperialKit_DrawStoneEmbankment((Vector3){x0, 0.0f, LamKinhSongNgocCenterZ(x0) + bank * 12.5f},
                                            (Vector3){x1, 0.0f, LamKinhSongNgocCenterZ(x1) + bank * 12.5f},
                                            12.85f, 9.0f);
        }
    }
    DrawLamKinhLotusPads((Vector3){2876.0f, LAM_KINH_RIVER_Y, 224.0f}, 13.0f, 24, 778u);
    // Riverbank canopy comes from the foliage grid (excluded only in the
    // channel), not the low-poly sacred trees used inside built courts.
}

static void DrawLamKinhPagodaWest(void) { DrawLamKinhPagodas(1); }
static void DrawLamKinhPagodaEast(void) { DrawLamKinhPagodas(0); }
static void DrawLamKinhPhuongWest(void) { DrawLamKinhPhuongHouses(1); }
static void DrawLamKinhPhuongEast(void) { DrawLamKinhPhuongHouses(0); }

static void DrawLamKinhGroupCb(void *idxPtr);

static const VillageSceneGroup kLamKinhGroups[] = {
    {{{2822, 6, 236}, {2848, 22, 264}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)0, {0,0,0,0}},
    {{{2880, 8, 256}, {2934, 24, 294}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)1, {2899.0f, 14.4f, 267.5f, 2914.0f}},
    {{{2904, 6, 206}, {3036, 24, 244}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)2, {2967.2f, 13.8f, 239.0f, 2972.8f}},
    {{{2988, 8, 192}, {3008, 20, 210}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)3, {2994.2f, 13.8f, 196.2f, 3001.8f}},
    {{{2956, 8, 174}, {2984, 26, 198}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)4, {0,0,0,0}},
    {{{2939, 8, 119}, {3001, 24, 181}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)5, {2944.5f, 14.0f, 165.0f, 2995.5f}},
    {{{2946, 8, 72},  {2997, 30, 126}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)6, {0,0,0,0}},
    {{{2940, 10, 37}, {3000, 28, 65}},  DrawLamKinhGroupCb, NULL, (void *)(intptr_t)7, {2958.0f, 15.8f, 58.0f, 2982.0f}},
    {{{2891, 0, 30},  {3049, 48, 190}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)8, {0,0,0,0}},
    {{{2846, 10, 142},{2886, 28, 182}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)9, {0,0,0,0}},
    {{{3028, 8, 248}, {3064, 22, 282}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)10, {3043.2f, 13.7f, 259.5f, 3057.0f}},
    {{{2928,8,124}, {2943,24,177}}, DrawLamKinhGallery, NULL, (void *)(intptr_t)-1, {0}},
    {{{2997,8,124}, {3012,24,177}}, DrawLamKinhGallery, NULL, (void *)(intptr_t)1, {0}},
    {{{2899,10,45}, {2947,28,102}}, DrawLamKinhShrines, NULL, NULL, {0}},
    {{{2993,10,45}, {3041,28,102}}, DrawLamKinhShrines, NULL, (void *)(intptr_t)6, {0}},
    {{{2982, 8, 258}, {3014, 22, 290}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)11, {2986.5f, 14.2f, 263.5f, 3005.5f}},
    {{{2914, 8, 294}, {2966, 24, 328}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)12, {2936.5f, 14.8f, 301.5f, 2943.5f}},
    {{{3064, 6, 230}, {3108, 22, 274}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)13, {3073.5f, 14.0f, 243.0f, 3098.0f}},
    {{{2856, 8, 272}, {2886, 24, 298}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)14, {2864.5f, 14.8f, 284.0f, 2875.5f}},
    {{{2760, 0,   0}, {3150, 36, 360}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)15, {2970.0f, 16.0f, 342.0f, 2962.0f}},
    {{{2760, 6,   0}, {2870, 48, 360}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)16, {2820.0f, 16.0f, 315.0f, 2820.0f}},
    {{{3070, 6,   0}, {3150, 48, 360}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)17, {3120.0f, 16.0f, 315.0f, 3120.0f}},
    {{{2760, 6,   0}, {2970, 26, 360}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)18, {0,0,0,0}},
    {{{2970, 6,   0}, {3150, 26, 360}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)19, {0,0,0,0}},
    {{{2840, 6, 200}, {3150, 26, 360}}, DrawLamKinhGroupCb, NULL, (void *)(intptr_t)20, {2970.0f, 15.0f, 300.0f, 2970.0f}},
    {{{2760,-8,0},{3150,128,360}}, DrawZonePropsCb, NULL, &s_lamKinhPatchData, {0,0,0,0}},
};

enum { LAM_KINH_GROUP_COUNT = (int)(sizeof(kLamKinhGroups) / sizeof(kLamKinhGroups[0])) };

static void DrawLamKinhGroupCb(void *idxPtr)
{
    static void (*const kFns[LAM_KINH_GROUP_COUNT])(void) = {
        DrawLamKinhWoodBridge, DrawLamKinhOuterMarket, DrawLamKinhWhiteBridge, DrawLamKinhAncientWell,
        DrawLamKinhNgoMon, DrawLamKinhSanRongAndTree, DrawLamKinhPalace, DrawLamKinhThaiMieu,
        DrawLamKinhInnerWall, DrawLamKinhVinhLang, DrawLamKinhTimberYard,
        DrawLamKinhFestivalYard, DrawLamKinhIndigoLane, DrawLamKinhKapokWharf, DrawLamKinhCargoWharf,
        DrawLamKinhOuterWall, DrawLamKinhPagodaWest, DrawLamKinhPagodaEast,
        DrawLamKinhPhuongWest, DrawLamKinhPhuongEast, DrawLamKinhSouthBank,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < LAM_KINH_GROUP_COUNT && kFns[idx]) kFns[idx]();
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
        if (OnApproach(x, z, 7.0f) || MapWorldStream_IsFoliageExcluded(&s_worldStream, x, z)) continue;
        if (x > 2925.0f && x < 3018.0f && z > 30.0f && z < 212.0f) continue;
        if (x > 2876.0f && x < 2940.0f && z > 256.0f && z < 298.0f) continue;
        if (fabsf(z - LamKinhSongNgocCenterZ(x)) < 14.0f && x > 2845.0f && x < 3095.0f) continue;
        if (x > 2848.0f && x < 2904.0f && z > 202.0f && z < 246.0f) continue;
        Vector3 p, n;
        SampleGroundSurfaceLamKinhMap(x, z, &p, &n);
        if (p.y < LAM_KINH_RIVER_Y - 0.1f) continue;
        const float r = 0.85f + 1.85f * UnitHash(s + 23u);
        const float h = r * (0.50f + 0.35f * UnitHash(s + 31u));
        MapProp_AddGroundedRock(&s_lamKinhRocks, p, r, h, 360.0f * UnitHash(s + 41u),
                            (i % 3 == 0) ? MAP_ROCK_RIVER_STONE : MAP_ROCK_BOULDER, LamKinhTerrainHeightCb, NULL);
    }
}

static bool LamKinhCitadel_IsFoliageExcluded(float x, float z, void *user)
{
    (void)user;
    const float dx = fabsf(x-2970);
    // Let grass return between the curved row of shrines and the rear hall.
    if (dx < 72 && z > 34 && z < 102) {
        const float r2 = dx*dx+(z-110.5f)*(z-110.5f);
        if (r2 > 52*52 && r2 < 73*73) return true;
        if (dx < 13 && z < 62) return true;
    }
    if (dx < 26 && z >= 72 && z < 122) return true;
    if (x > 3027.0f && x < 3106.0f && z > 246.0f && z < 278.0f) return true;
    if (x > 2982.0f && x < 3014.0f && z > 258.0f && z < 290.0f) return true; // Sân hội phường thợ
    if (x > 2914.0f && x < 2964.0f && z > 294.0f && z < 328.0f) return true; // Xóm nhuộm chàm
    if (x > 2856.0f && x < 2886.0f && z > 272.0f && z < 298.0f) return true; // Bến hàng
    if (x > 2823.0f && x < 2847.0f && z > 239.0f && z < 261.0f) return true;
    if (dx < 30 && z >= 119 && z <= 182) return true;
    if (dx >= 29 && dx < 41 && z >= 125 && z <= 176) return true;
    if (dx < 78 && (fabsf(z-186)<1.2f || fabsf(z-34)<1.2f)) return true;
    if (fabsf(dx-76)<1.2f && z>32 && z<188) return true;
    if (dx < 10 && z > 180 && z < 212) return true;
    if (x > 2989 && x < 3007 && z > 188 && z < 207) return true;
    if (x > 2880.0f && x < 2936.0f && z > 258.0f && z < 294.0f) return true; // Chợ Ngoài
    if (x > 2850.0f && x < 2884.0f && z > 144.0f && z < 178.0f) return true; // Vĩnh Lăng pad
    // Outer-city quarters, wall curtain, market street and pagoda squares.
    if (x > 2782.0f && x < 2878.0f && z > 14.0f && z < 128.0f) return true;   // NW phường
    if (x > 3062.0f && x < 3138.0f && z > 14.0f && z < 128.0f) return true;   // NE phường
    if (x > 2782.0f && x < 2892.0f && z > 248.0f && z < 338.0f) return true;  // SW phường
    if (x > 3048.0f && x < 3138.0f && z > 248.0f && z < 338.0f) return true;  // SE phường
    if (x > 2792.0f && x < 2840.0f && z > 140.0f && z < 232.0f) return true;  // west strip
    if (x > 3104.0f && x < 3132.0f && z > 140.0f && z < 232.0f) return true;  // east strip
    if (fabsf(x - 2970.0f) < 14.0f && z > 238.0f && z < 342.0f) return true;  // market street
    if ((fabsf(x - 2768.0f) < 2.5f || fabsf(x - 3142.0f) < 2.5f) && z > 0.0f && z < 342.0f) return true;
    if ((fabsf(z - 8.0f) < 2.5f || fabsf(z - 342.0f) < 2.5f) && x > 2768.0f && x < 3142.0f) return true;
    for (size_t i = 0; i < sizeof(kLamKinhPagodas) / sizeof(kLamKinhPagodas[0]); ++i) {
        const float dx = x - kLamKinhPagodas[i][0], dz = z - kLamKinhPagodas[i][1];
        if (dx * dx + dz * dz < 27.0f * 27.0f) return true;
    }
    if (fabsf(z - LamKinhSongNgocCenterZ(x)) < 14.5f && x > 2845.0f && x < 3140.0f) return true;
    if (x > 2848.0f && x < 2904.0f && z > 202.0f && z < 246.0f) return true; // Hồ Tây
    return MapZoneData_IsFoliageExcluded(&s_lamKinhPatchData, x, z);
}

static bool LamKinhCitadel_LoadZone(void *user)
{
    (void)user;
    if (s_lamKinhLoaded) return true;
    VillageScene_Init(&s_lamKinhScene, kLamKinhGroups, LAM_KINH_GROUP_COUNT - (s_lamKinhPatchData.propCount == 0));
    s_lamKinhScene.coldBakeBudget = 2;
    if (s_region.heights) {
        MapProp_BuildRegionPatchMesh(&s_lamKinhPatch, false, 30.0f, CreatePatchGroundMeshCb, &s_lamKinhPatch);
        s_lamKinhGardenBanyan = MapProp_BakeLandmarkTreeLods(Grounded(2944.0f, 174.0f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.0f, .seed = 9187u,
            .barkStyle = MAP_BARK_MOSSY,
            .sampleGroundY = LamKinhGroundHeightCb,
        });
        // Sông Ngọc and woodland creek via unified transparent MapWaterSurface renderer
        Vector2 songNgocPts[96];
        for (int i = 0; i < 96; ++i) {
            const float x = Lerp(2902.0f, 3132.0f, (float)i / 95.0f);
            songNgocPts[i] = (Vector2){x, LamKinhSongNgocCenterZ(i == 1 ? 2902.0f : x)};
        }
        const Color riverShallow = {38, 92, 90, 255};
        const Color riverDeep = {10, 34, 46, 255};
        Model songNgocMesh = MapProp_CreateRiverRibbon(songNgocPts, 96, 14.5f, LAM_KINH_RIVER_Y, 15,
                                                       riverShallow, riverDeep, 1.8f,
                                                       LamKinhTerrainHeightCb, NULL);
        MapWaterConfig riverCfg = MapProp_DefaultRiverWaterConfig(riverShallow, riverDeep, 1.8f, (Vector2){0.28f, 0.06f}, 8801u);
        riverCfg.opacityScale = 0.56f;
        s_lamKinhRiverSurf = MapProp_WrapDepthWaterModel(songNgocMesh, riverCfg);

        Vector2 creek[15];
        for (int i = 0; i < 15; ++i) {
            const float offset = (i - 7) * 1.41421356f;
            creek[i] = (Vector2){2835.0f + offset, 250.0f - offset};
        }
        const Color creekShallow = {48, 96, 84, 255};
        const Color creekDeep = {16, 46, 48, 255};
        Model creekMesh = MapProp_CreateRiverRibbon(creek, 15, 5.5f, kCreekY, 9,
                                                    creekShallow, creekDeep, 1.1f, LamKinhTerrainHeightCb, NULL);
        MapWaterConfig creekCfg = MapProp_DefaultRiverWaterConfig(creekShallow, creekDeep, 1.1f, (Vector2){0.22f, -0.22f}, 8802u);
        creekCfg.opacityScale = 0.52f;
        s_woodCreekSurf = MapProp_WrapDepthWaterModel(creekMesh, creekCfg);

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
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2998, 200, 2.55f, 2.55f, 13.7f, true);
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2970, 60, 0.85f, 0.85f, 16.4f, true);
    for (int side = -1; side <= 1; side += 2) {
        MapProp_AddSolidCollider(&s_lamKinhSolids, kWhiteCenter.x + side * (kWhiteWidth * 0.5f - 0.18f),
                                 kWhiteCenter.z, 0.11f, kWhiteLength * 0.5f, 15.2f, false);
        MapProp_AddSolidCollider(&s_lamKinhSolids, kCourt.x+side*kGalleryOffset,kCourt.z,5,23.5f,19.8f,false);
        MapProp_AddSolidCollider(&s_lamKinhSolids, 2970+side*6.35f,186,1.0f,4.6f,18,false);
        MapProp_AddSolidCollider(&s_lamKinhSolids, 2970+side*2.3f,186,0.50f,4.85f,18,false);
        MapProp_AddSolidCollider(&s_lamKinhSolids, 2970+side*2.45f,193.25f,0.69f,0.69f,14.5f,true);
        for (int j = 0; j < 3; ++j)
            MapProp_AddSolidCollider(&s_lamKinhSolids,2970+side*25.5f,129+j*18,0.24f,0.24f,14.2f,true);
    }
    for (size_t i = 0; i < sizeof(kInnerWalls) / sizeof(kInnerWalls[0]); ++i) {
        const Vector3 a = kInnerWalls[i].start, b = kInnerWalls[i].end;
        const int n = (int)ceilf(Vector3Distance(a, b) / 15.0f);
        for (int j = 0; j < n; ++j) {
            const Vector3 mid = Vector3Lerp(a, b, (j + 0.5f) / n);
            MapProp_AddSolidCollider(&s_lamKinhSolids, mid.x, mid.z,
                fmaxf(0.65f, fabsf(b.x - a.x) / (2 * n)), fmaxf(0.65f, fabsf(b.z - a.z) / (2 * n)),
                GetGroundHeightLamKinhMap(mid.x, mid.z) + kInnerWalls[i].height, false);
        }
    }
    for (int i = 0; i < 9; ++i) {
        float yaw;
        const Vector3 pos = ThaiMieuLocation(i, &yaw);
        // Four slices follow the rotated shrine more closely than a single
        // enclosing AABB, leaving the gaps between neighboring halls open.
        const float c = cosf(yaw*DEG2RAD), sn = sinf(yaw*DEG2RAD);
        for (int j = 0; j < 4; ++j) {
            const float dx = (j-1.5f)*3.4f;
            MapProp_AddSolidCollider(&s_lamKinhSolids,pos.x+c*dx,pos.z-sn*dx,
                1.7f*c+5.3f*fabsf(sn),5.3f*c+1.7f*fabsf(sn),pos.y+4.65f,false);
        }
        MapProp_AddSolidCollider(&s_lamKinhSolids,pos.x+6.4f*sn,pos.z+6.4f*c,
                                 2.2f*c+1.1f*fabsf(sn),1.1f*c+2.2f*fabsf(sn),pos.y+0.95f,false);
    }
    MapProp_AddSolidCollider(&s_lamKinhSolids,2944,174,1,1,20,true);
    MapProp_AddSolidCollider(&s_lamKinhSolids,kPalace.x,kPalace.z,19,23,25,false);
    for (int i = -1; i <= 1; ++i)
        MapProp_AddSolidCollider(&s_lamKinhSolids,kPalace.x+i*11,kPalace.z+25.1f,
                                 i ? 2.45f : 4.45f,2.1f,14.6f,false);
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2862.0f, 153.5f, 5.6f, 5.6f, 19.0f, false);  // Vĩnh Lăng tumulus
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2875.5f, 169.5f, 3.8f, 3.8f, 21.0f, false);  // Nhà Bia Vĩnh Lăng
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3046.8f, 268.8f, 2.3f, 1.2f, 14.5f, false);  // Bãi gỗ phường thợ
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3057.0f, 255.5f, 2.1f, 1.4f, 15.8f, false);  // Lò rèn bác Dần
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2996.0f, 279.8f, 1.6f, 0.7f, 14.8f, false);  // Giá nhạc cụ sân hội
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2922.0f, 310.0f, 2.7f, 3.8f, 16.5f, false);  // Nhà ông Hòe
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2954.0f, 310.0f, 2.7f, 4.2f, 16.5f, false);  // Gian dệt/may xóm nhuộm
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2945.5f, 310.0f, 1.1f, 1.1f, 14.4f, false);  // Chum nhuộm chàm
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3098.0f, 260.0f, 2.7f, 3.9f, 16.0f, false);  // Nhà bà Hến
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3084.0f, 253.5f, 1.5f, 0.7f, 14.8f, false);  // Sào phơi lưới
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2870.0f, 278.5f, 5.8f, 3.4f, 17.5f, false);  // Kho bến hàng Lam Kinh
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2958.0f, 132.0f, 0.85f, 0.85f,
                             GetGroundHeightLamKinhMap(2958.0f, 132.0f) + 2.0f, true);   // Đỉnh đồng tây
    MapProp_AddSolidCollider(&s_lamKinhSolids, 2982.0f, 132.0f, 0.85f, 0.85f,
                             GetGroundHeightLamKinhMap(2982.0f, 132.0f) + 2.0f, true);   // Đỉnh đồng đông
    // Outer-city houses (yaw ±90: depth spans world X, width spans world Z).
    for (int i = 0;; ++i) {
        LamKinhHouse h;
        if (!LamKinhOuterHouse(i, &h)) break;
        MapProp_AddSolidCollider(&s_lamKinhSolids, h.x, h.z, h.d * 0.5f + 0.9f, h.w * 0.5f + 0.3f,
                                 GetGroundHeightLamKinhMap(h.x, h.z) + h.h + 1.6f, false);
    }
    // La Thành curtain runs (gaps at the gates stay open).
    for (size_t i = 0; i < sizeof(kLamKinhWallRuns) / sizeof(kLamKinhWallRuns[0]); ++i) {
        const float *r = kLamKinhWallRuns[i];
        const float len = hypotf(r[2] - r[0], r[3] - r[1]);
        const int n = (int)ceilf(len / 15.0f);
        for (int j = 0; j < n; ++j) {
            const float mx = Lerp(r[0], r[2], ((float)j + 0.5f) / n);
            const float mz = Lerp(r[1], r[3], ((float)j + 0.5f) / n);
            MapProp_AddSolidCollider(&s_lamKinhSolids, mx, mz,
                fmaxf(fabsf(r[2] - r[0]) / (2 * n), 0.85f), fmaxf(fabsf(r[3] - r[1]) / (2 * n), 0.85f),
                GetGroundHeightLamKinhMap(mx, mz) + 5.4f, false);
        }
    }
    // Gatehouses: side piers and jambs block the flanks, portals stay open.
    for (size_t i = 0; i < sizeof(kLamKinhGates) / sizeof(kLamKinhGates[0]); ++i) {
        const float gx = kLamKinhGates[i][0], gz = kLamKinhGates[i][1], yaw = kLamKinhGates[i][2];
        const float c = cosf(yaw * DEG2RAD), s = sinf(yaw * DEG2RAD);
        const float gy = GetGroundHeightLamKinhMap(gx, gz);
        for (int side = -1; side <= 1; side += 2) {
            const float lx = side * 6.35f;
            MapProp_AddSolidCollider(&s_lamKinhSolids, gx + lx * c, gz - lx * s,
                fabsf(c) * 1.0f + fabsf(s) * 4.6f, fabsf(s) * 1.0f + fabsf(c) * 4.6f, gy + 5.2f, false);
            const float jx = side * 2.3f;
            MapProp_AddSolidCollider(&s_lamKinhSolids, gx + jx * c, gz - jx * s,
                fabsf(c) * 0.5f + fabsf(s) * 4.85f, fabsf(s) * 0.5f + fabsf(c) * 4.85f, gy + 5.2f, false);
            const float ux = side * 2.45f, uz = 7.25f;
            MapProp_AddSolidCollider(&s_lamKinhSolids, gx + ux * c + uz * s, gz - ux * s + uz * c,
                                     0.9f, 0.9f, gy + 2.2f, true);
        }
    }
    for (size_t i = 0; i < sizeof(kLamKinhTowers) / sizeof(kLamKinhTowers[0]); ++i) {
        const float x = kLamKinhTowers[i][0], z = kLamKinhTowers[i][1];
        MapProp_AddSolidCollider(&s_lamKinhSolids, x, z, 5.3f, 5.0f,
                                 GetGroundHeightLamKinhMap(x, z) + 8.2f, false);
    }
    for (size_t i = 0; i < sizeof(kLamKinhPagodas) / sizeof(kLamKinhPagodas[0]); ++i) {
        const float cx = kLamKinhPagodas[i][0], cz = kLamKinhPagodas[i][1];
        MapProp_AddSolidCollider(&s_lamKinhSolids, cx, cz, 10.2f, 10.2f,
                                 GetGroundHeightLamKinhMap(cx, cz) + 12.0f, false);
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sz = -1; sz <= 1; sz += 2) {
                const float x = cx + sx * 18.5f, z = cz + sz * 13.5f;
                MapProp_AddSolidCollider(&s_lamKinhSolids, x, z, 0.55f, 0.55f,
                                         GetGroundHeightLamKinhMap(x, z) + 6.5f, true);
            }
    }
    for (size_t i = 0; i < sizeof(kLamKinhBanners) / sizeof(kLamKinhBanners[0]); ++i) {
        const float x = kLamKinhBanners[i][0], z = kLamKinhBanners[i][1];
        MapProp_AddSolidCollider(&s_lamKinhSolids, x, z, 0.45f, 0.45f,
                                 GetGroundHeightLamKinhMap(x, z) + kLamKinhBanners[i][2], true);
    }
    for (size_t i = 0; i < sizeof(kLamKinhEnclosureTrees) / sizeof(kLamKinhEnclosureTrees[0]); ++i) {
        const float x = kLamKinhEnclosureTrees[i][0], z = kLamKinhEnclosureTrees[i][1];
        MapProp_AddSolidCollider(&s_lamKinhSolids, x, z, 0.55f, 0.55f,
                                 GetGroundHeightLamKinhMap(x, z) + 6.5f, true);
    }
    for (size_t i = 0; i < sizeof(kLamKinhStreetStalls) / sizeof(kLamKinhStreetStalls[0]); ++i) {
        const float x = kLamKinhStreetStalls[i][0], z = kLamKinhStreetStalls[i][1];
        MapProp_AddSolidCollider(&s_lamKinhSolids, x, z, 1.5f, 2.0f,
                                 GetGroundHeightLamKinhMap(x, z) + 2.6f, false);
    }
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3115.7f, 229.0f, 0.18f, 16.0f, 15.2f, false);  // cầu gỗ đông
    MapProp_AddSolidCollider(&s_lamKinhSolids, 3120.3f, 229.0f, 0.18f, 16.0f, 15.2f, false);
    MapZoneData_AddColliders(&s_lamKinhPatchData, &s_lamKinhSolids);
    s_lamKinhLoaded = true;
    return true;
}

static void LamKinhCitadel_UnloadZone(void *user)
{
    (void)user;
    VillageScene_Unload(&s_lamKinhScene);
    MapProp_UnloadLandmarkTree(&s_lamKinhGardenBanyan);
    MapProp_UnloadWaterSurface(&s_lamKinhRiverSurf);
    MapProp_UnloadWaterSurface(&s_woodCreekSurf);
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
    const bool renderWater = !(MapManager_GetDevHiddenLayers() & MAP_DEV_LAYER_WATER);
    if (s_lamKinhWestLakeSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhWestLakeSurf, dt);
        if (renderWater) MapProp_PrepareWaterSurface(&s_lamKinhWestLakeSurf);
    }
    if (s_lamKinhWellSurf.ready) {
        MapProp_UpdateWaterSurface(&s_lamKinhWellSurf, dt);
        if (renderWater) MapProp_PrepareWaterSurface(&s_lamKinhWellSurf);
    }
}

static void LamKinhCitadel_PrepareZone(Camera3D camera, const MapLightingController *lighting, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    if (!(hidden & MAP_DEV_LAYER_TREES)) MapProp_PrepareLandmarkTree(&s_lamKinhGardenBanyan, camera);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS) && !s_anyArchLoaded && s_villageStatic.shader.id != 0) {
        VillageScene_Sync(&s_lamKinhScene, lighting, BaiDauGroupVariantCb, NULL, BaiDauBeforeBakeCb, NULL);
        s_villageCaster = (Shader){0};
    }
}

static void LamKinhCitadel_DrawOpaqueZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS))
        VillageScene_DrawOpaque(&s_lamKinhScene, eye, s_villageStatic, surfaceState, s_villageDebug, useBaked);

    if (!(hidden & MAP_DEV_LAYER_TREES) && s_lamKinhGardenBanyan.detail.meshCount > 0) {
        const Vector3 center = Vector3Lerp(s_lamKinhGardenBanyan.bounds.min, s_lamKinhGardenBanyan.bounds.max, 0.5f);
        if (Vector3DistanceSqr(eye, center) < 240.0f * 240.0f && MapProp_IsBoxVisible(s_lamKinhGardenBanyan.bounds)) {
            BeginVillageReceiver(s_landmarkSurface, false);
            MapProp_DrawLandmarkTree(&s_lamKinhGardenBanyan, PhaseColor(WHITE), s_landmarkSurface.shader, (Shader){0}, false);
            if (s_landmarkSurface.shader.id) EndShaderMode();
        }
    }

    if (!(hidden & MAP_DEV_LAYER_ROCKS)) MapProp_DrawRockSystem(&s_lamKinhRocks, false);

    if (!(hidden & MAP_DEV_LAYER_WATER)) {
        if (s_lamKinhWestLakeSurf.ready) MapProp_DrawWaterBed(&s_lamKinhWestLakeSurf, s_time);
        if (s_lamKinhWellSurf.ready) MapProp_DrawWaterBed(&s_lamKinhWellSurf, s_time);
    }

    if (!(hidden & MAP_DEV_LAYER_BUILDINGS)) {
        SyncVillageKitContext(false);
        s_villageReceivesShadow = true;
        VillageScene_DrawOverlayAndDynamic(&s_lamKinhScene, s_villageStatic, s_villageBatch,
                                           surfaceState, s_villageDebug, useBaked);
        s_villageReceivesShadow = false;
    }
}

static void LamKinhCitadel_DrawTransparentZone(Vector3 eye, void *user)
{
    (void)eye;
    (void)user;
    if (!s_region.heights) return;
    if (s_woodCreekSurf.ready) MapProp_DrawWaterOverlay(&s_woodCreekSurf, s_time);
    if (s_lamKinhRiverSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhRiverSurf, s_time);
    if (s_lamKinhWestLakeSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhWestLakeSurf, s_time);
    if (s_lamKinhWellSurf.ready) MapProp_DrawWaterOverlay(&s_lamKinhWellSurf, s_time);
}

static void LamKinhCitadel_DrawCastersZone(Shader depth, bool staticPass, Matrix lightVP, void *user)
{
    (void)user;
    if (!s_region.heights) return;
    const unsigned int hidden = MapManager_GetDevHiddenLayers();
    const bool useBaked = (!s_anyArchLoaded && s_villageStatic.shader.id != 0);
    if (!(hidden & MAP_DEV_LAYER_BUILDINGS))
        VillageScene_DrawShadowCasters(&s_lamKinhScene, depth, staticPass, lightVP, useBaked);
    if (!(hidden & MAP_DEV_LAYER_TREES) && s_lamKinhGardenBanyan.detail.meshCount > 0 &&
        MapProp_IsBoxInLight(s_lamKinhGardenBanyan.bounds, lightVP)) {
        MapProp_DrawLandmarkTree(&s_lamKinhGardenBanyan, WHITE, (Shader){0}, depth, staticPass);
    }
    if (!(hidden & MAP_DEV_LAYER_ROCKS)) MapProp_DrawRockSystemShadowCasters(&s_lamKinhRocks, depth);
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
    const bool river = x >= 2902.0f && x <= 3132.0f && fabsf(z - LamKinhSongNgocCenterZ(x)) <= 14.5f;
    const bool lake = x >= 2850.0f && x <= 2902.0f && z >= 204.0f && z <= 244.0f;
    const bool creek = fabsf((x - 2835) - (z - 250)) <= 14.0f * 1.41421356f &&
                       fabsf((x - 2835) + (z - 250)) <= 5.5f * 1.41421356f;
    if (!river && !lake && !creek) return false;
    const float surface = creek ? kCreekY : LAM_KINH_RIVER_Y;
    const float depth = surface - LamKinhTerrainHeightCb(x, z, NULL);
    if (depth <= 0.0f) return false;
    if (outSurfaceY) *outSurfaceY = surface;
    if (outWaterDepth) *outWaterDepth = depth;
    return true;
}

static void DrawLamKinhProxySilhouette(void *user)
{
    (void)user;
    // Distant proxy preserves the cross halls and the nine separate roofs.
    const Color wallCol = PhaseColor((Color){124,68,45,255});
    const Color roofCol = PhaseColor((Color){130,83,64,255});
    const Color stoneCol = PhaseColor((Color){142,138,126,255});
    for (int side = -1; side <= 1; side += 2) {
        const float z = kPalace.z+side*15.5f;
        VillageBake_EmitCube((Vector3){2970,16.2f,z},38,6.8f,14,wallCol);
        VillageBake_EmitCube((Vector3){2970,21.7f,z},40,4.2f,16,roofCol);
        VillageBake_EmitCube((Vector3){2970+side*kGalleryOffset,16,kCourt.z},10,6,47,roofCol);
    }
    VillageBake_EmitCube((Vector3){2970,18.6f,kPalace.z},18,11.6f,17,wallCol);
    for (int i = 0; i < 9; ++i) {
        float yaw;
        const Vector3 p = ThaiMieuLocation(i,&yaw);
        VillageBake_EmitCube((Vector3){p.x,17,p.z},12,4.8f,10,wallCol);
        VillageBake_EmitCube((Vector3){p.x,20.8f,p.z},15,2.8f,13,roofCol);
    }
    // Ngọ Môn gate (2970, 186)
    VillageBake_EmitCube((Vector3){2970.0f, 15.6f, 186.0f}, 16.0f, 5.2f, 8.0f, stoneCol);
    VillageBake_EmitCube((Vector3){2970.0f, 19.6f, 186.0f}, 18.0f, 2.8f, 10.0f, roofCol);
    // Vĩnh Lăng tumulus & pavilion (2862, 158)
    VillageBake_EmitCube((Vector3){2862.0f, 18.2f, 158.0f}, 12.0f, 4.2f, 12.0f, stoneCol);
    VillageBake_EmitCube((Vector3){2875.5f, 19.5f, 169.5f}, 7.5f, 5.5f, 7.5f, roofCol);
    // La Thành outer curtain, gatehouses, watchtowers and lầu chuông towers.
    VillageBake_EmitCube((Vector3){2955.0f, 15.8f, 342.0f}, 374.0f, 4.6f, 1.6f, stoneCol);
    VillageBake_EmitCube((Vector3){2955.0f, 15.8f,   8.0f}, 374.0f, 4.6f, 1.6f, stoneCol);
    VillageBake_EmitCube((Vector3){2768.0f, 15.8f, 175.0f}, 1.6f, 4.6f, 334.0f, stoneCol);
    VillageBake_EmitCube((Vector3){3142.0f, 15.8f, 175.0f}, 1.6f, 4.6f, 334.0f, stoneCol);
    for (size_t i = 0; i < sizeof(kLamKinhGates) / sizeof(kLamKinhGates[0]); ++i) {
        VillageBake_EmitCube((Vector3){kLamKinhGates[i][0], 17.5f, kLamKinhGates[i][1]}, 17.0f, 7.0f, 12.0f, stoneCol);
        VillageBake_EmitCube((Vector3){kLamKinhGates[i][0], 22.5f, kLamKinhGates[i][1]}, 19.0f, 3.0f, 14.0f, roofCol);
    }
    for (size_t i = 0; i < sizeof(kLamKinhTowers) / sizeof(kLamKinhTowers[0]); ++i) {
        VillageBake_EmitCube((Vector3){kLamKinhTowers[i][0], 19.0f, kLamKinhTowers[i][1]}, 11.0f, 9.0f, 11.0f, stoneCol);
        VillageBake_EmitCube((Vector3){kLamKinhTowers[i][0], 25.5f, kLamKinhTowers[i][1]}, 14.0f, 4.0f, 14.0f, roofCol);
    }
    for (size_t i = 0; i < sizeof(kLamKinhPagodas) / sizeof(kLamKinhPagodas[0]); ++i) {
        const float px = kLamKinhPagodas[i][0], pz = kLamKinhPagodas[i][1];
        for (int j = 0; j < 5; ++j) {
            const float w = 15.0f - (float)j * 2.29f;
            VillageBake_EmitCube((Vector3){px, 16.5f + (float)j * 5.05f, pz}, w, 4.5f, w, roofCol);
        }
        VillageBake_EmitCube((Vector3){px, 44.0f, pz}, 3.0f, 6.0f, 3.0f, roofCol);
    }
}

static const VillageSceneGroup kLamKinhProxyGroups[1] = {
    {{{2760.0f, 10.0f, 0.0f}, {3150.0f, 40.0f, 360.0f}}, DrawLamKinhProxySilhouette, NULL, NULL, {0,0,0,0}},
};

static void LamKinhCitadel_DrawProxyZone(Vector3 eye, const MapSurfaceLightingState *surfaceState, void *user)
{
    (void)user;
    if (!s_region.heights || s_villageStatic.shader.id == 0) return;
    if (MapManager_GetDevHiddenLayers() & MAP_DEV_LAYER_BUILDINGS) return;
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
