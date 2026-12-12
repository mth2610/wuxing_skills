static const Vector2 kBambooGroves[] = {
    {-13, -44}, {-13, -52}, {-15, -56}, {-18, -60}, {-22, -63}, {-25, -66},
    {-31, -62}, {-36, -64}, {-32, -71}, {-34, -76}, {-39, -84}, {-48, -88},
    {-48, -57}, {-49, -61}, {-53, -67}, {-57, -66}, {-59, -71}, {-62, -76}, {-56, -86},
    {-50, -45}, {-44, -48}, {-42, -43}, {-39, -41}, {-37, -47}, {-31, -40},
    {6, 39}, {6, 49}, {9, 52}, {14, 50}, {16, 49}, {17, 54}, {20, 50}, {25, 52}, {30, 49},
    {-55, 49}, {-58, 57}, {-61, 64}, {-49, 63}, {-51, 69}, {-45, 55},
};

static const Vector3 kVillageRocks[] = {
    {-57.3f, 1.85f, -76.0f}, {-55.2f, 1.20f, -77.9f}, {-50.1f, 1.50f, -86.2f},
    {-47.4f, 1.65f, -66.8f}, {-53.5f, 1.45f, -67.1f}, {-44.4f, 1.10f, -86.0f},
    {-22.0f, 0.77f, -48.0f}, {-32.1f, 0.71f, -44.6f}, {-40.5f, 0.70f, -48.7f},
    {-63.8f, 0.68f, -27.9f}, {-65.5f, 0.78f, -31.0f}, {-63.4f, 0.54f, -19.5f},
};

static MapFloraSystem s_flora;
static MapMeadowSurface s_rice;
static Model s_riceDikes;
static const float kRiceWind = 0.078f;
static MapRockSystem s_villageRocks;
static MapDebrisSystem s_groundDebris;

static bool InYard(float x, float z, float cx, float cz, float width, float depth)
{
    return fabsf(x - cx) < width * 0.5f && fabsf(z - cz) < depth * 0.5f;
}

static bool NearBankEvent(float x, float z)
{
    return InYard(x, z, -60.0f, -26.0f, 19.0f, 12.0f);
}

static float VillageRoadClearance(float x, float z)
{
    const Vector2 p = {x, z};
    float verge = 1.0e9f;
    for (size_t i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); ++i)
        verge = fminf(verge, PointSegmentDistance(p, kPaths[i].a, kPaths[i].b) - kPaths[i].halfWidth);
    return verge;
}

static bool VillageFoliageClear(float x, float z, float clearance)
{
    if (InYard(x, z, 52.8f, 20.0f, 16.0f + clearance, 13.4f + clearance) ||
        InYard(x, z, 17.0f, -16.5f, 33.5f + clearance, 29.0f + clearance) ||
        InYard(x, z, -7.0f, -39.0f, 15.0f + clearance, 13.2f + clearance) ||
        InYard(x, z, 21.8f, 34.5f, 20.0f + clearance, 14.7f + clearance) ||
        InYard(x, z, 18.0f, 42.5f, 15.0f + clearance, 6.5f + clearance) ||
        InYard(x, z, -40.0f, -60.0f, 5.5f + clearance, 6.0f + clearance)) return false;
    return VillageRoadClearance(x, z) >= clearance;
}

static bool SampleFertileGround(float x, float z, Vector3 *ground)
{
    Vector3 normal;
    SampleGroundSurfaceLamKinhMap(x, z, ground, &normal);
    return ground->y >= WATER_Y + 0.08f && normal.y >= 0.71f;
}

static MapMeadowPlacement VillageTuft(Vector3 position, float height, float radius, uint32_t seed)
{
    return (MapMeadowPlacement){position, radius, height, 360.0f * UnitHash(seed), UnitHash(seed + 137u)};
}

static float VillageRectDistance(float x, float z, float cx, float cz, float width, float depth)
{
    const float dx = fmaxf(fabsf(x - cx) - width * 0.5f, 0.0f);
    const float dz = fmaxf(fabsf(z - cz) - depth * 0.5f, 0.0f);
    return hypotf(dx, dz);
}

// Rain drip line just outside a hall wall stays lush even inside the swept
// yard rect; the yard exclusion would otherwise leave a bare ring.
static bool VillageInDripRing(float x, float z)
{
    static const float halls[][4] = {
        {20.0f, 33.0f, 11.0f, 9.0f}, {-7.0f, -39.0f, 12.0f, 9.0f},
        {57.0f, 17.8f, 2.5f, 6.6f}, {28.0f, -24.6f, 4.4f, 5.2f},
        {27.8f, 34.0f, 3.7f, 4.7f}, {17.0f, -25.0f, 13.7f, 9.5f},
    };
    // The annex drip line overlaps the home. Check every footprint before
    // allowing the yard override, including the step and threshold clearances.
    if (InYard(x, z, kHome.doorX, kHome.z + 0.5f * kHome.depth, kHome.doorWidth + 1.0f, 5.0f) ||
        InYard(x, z, kWorkshop.doorX, kWorkshop.z + 0.5f * kWorkshop.depth, kWorkshop.doorWidth + 1.0f, 5.0f) ||
        InYard(x, z, 17.0f, -19.9f, 8.0f, 2.8f) || InYard(x, z, 14.6f, 40.2f, 4.0f, 5.2f))
        return false;
    float nearest = 2.6f;
    for (size_t i = 0; i < sizeof(halls) / sizeof(halls[0]); ++i) {
        const float d = VillageRectDistance(x, z, halls[i][0], halls[i][1], halls[i][2], halls[i][3]);
        nearest = fminf(nearest, d);
    }
    return nearest > 0.42f && nearest < 2.6f;
}

// Soil moisture proxy: base swale field + wet bands landward of the river
// waterline and along the stream corridor.
static float VillageMoisture(float x, float z)
{
    float moisture = 0.22f + 0.20f * (0.5f + 0.5f * sinf(x * 0.19f + z * 0.14f) * cosf(z * 0.12f));
    const float bankDist = x - RiverBank(z);
    moisture += 0.55f * (1.0f - Smooth(0.0f, 13.0f, bankDist)) * Smooth(-16.0f, -2.0f, bankDist);
    moisture += 0.38f * (1.0f - Smooth(1.0f, 6.0f, fabsf(z - StreamZ(x)))) *
                Smooth(-68.0f, -58.0f, x) * (1.0f - Smooth(-19.0f, -12.0f, x));
    return Clamp(moisture, 0.0f, 1.0f);
}

// Acceptance probability for one grass candidate. Dry open ground stays
// sparse; canopy drip zones, house drip lines and path verges go thick.
static float VillageGrassDensity(float x, float z, float moisture)
{
    float density = 0.14f + 0.58f * moisture;
    for (size_t i = 0; i < sizeof(kBroadleafPosition) / sizeof(kBroadleafPosition[0]); ++i) {
        const float d = Vector2Distance((Vector2){x, z}, kBroadleafPosition[i]);
        density += 0.34f * (1.0f - Smooth(0.55f, 1.12f, d / 5.0f));
    }
    for (size_t i = 0; i < sizeof(kBambooGroves) / sizeof(kBambooGroves[0]); ++i) {
        const float d = Vector2Distance((Vector2){x, z}, kBambooGroves[i]);
        density += 0.26f * (1.0f - Smooth(0.55f, 1.12f, d / 2.6f));
    }
    static const float landmarks[][3] = {{2.0f, -18.8f, 6.0f}, {-60.6f, -35.3f, 5.0f}, {-52.1f, -75.0f, 3.5f}};
    for (size_t i = 0; i < sizeof(landmarks) / sizeof(landmarks[0]); ++i) {
        const float d = hypotf(x - landmarks[i][0], z - landmarks[i][1]);
        density += 0.34f * (1.0f - Smooth(0.55f, 1.12f, d / landmarks[i][2]));
    }
    if (VillageInDripRing(x, z)) density += 0.38f;
    const float verge = VillageRoadClearance(x, z);
    density += 0.16f * (1.0f - Smooth(0.3f, 1.6f, verge)) * Smooth(0.05f, 0.3f, verge);
    const float hx = (x + 51.0f) / 35.0f;
    const float hz = (z + 77.0f) / 34.0f;
    density *= 0.55f + 0.45f * Smooth(0.25f, 1.0f, sqrtf(hx * hx + hz * hz));
    return Clamp(density, 0.0f, 1.0f);
}

// Coherent multi-metre patch field: acceptance follows patches, so tufts
// gather into natural colonies with bare ground between them instead of a
// per-cell salt-and-pepper sprinkle at the same average density.
static float VillagePatchNoise(float x, float z)
{
    const float a = sinf(x * 0.83f + 1.7f * sinf(z * 0.61f + x * 0.21f));
    const float b = cosf(z * 0.97f + 1.5f * cosf(x * 0.53f - z * 0.18f));
    const float c = sinf((x + z) * 0.37f + 1.3f * sinf(x * 0.29f));
    return Clamp(0.5f + 0.34f * a + 0.30f * b * c + 0.12f * a * b, 0.0f, 1.0f);
}

// The full grid covers the bend of the river and the village up to the
// paddies. Visit all rows even if a future habitat change fills the atlas.
static int PlaceVillageGrass(MapMeadowPlacement *grass, int capacity)
{
    if (!grass || capacity <= 0) return 0;
    enum { COLS = 720, ROWS = 840 };
    const float spacing = 0.23f;
    int accepted = 0;
    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < COLS; ++col) {
            const uint32_t seed = (uint32_t)(row * COLS + col) * 2654435761u;
            const float x = -94.0f + spacing * (col + UnitHash(seed));
            const float z = -93.0f + spacing * (row + UnitHash(seed + 413u));
            if (x < RiverBank(z) || InYard(x, z, 73.5f, 16.0f, 7.5f, 153.0f)) continue;
            if (!VillageFoliageClear(x, z, 0.30f) &&
                (!VillageInDripRing(x, z) || VillageRoadClearance(x, z) < 0.30f)) continue;
            const float moisture = VillageMoisture(x, z);
            const float patch = VillagePatchNoise(x, z);
            const float density = VillageGrassDensity(x, z, moisture);
            const float bed = VillageStreamMask(x, z);
            const float chance = (0.13f + 1.25f * density) * (0.20f + 1.28f * patch)
                               * (1.0f - 0.97f * bed);
            if (UnitHash(seed + 987u) >= chance) continue;
            Vector3 ground;
            if (!SampleFertileGround(x, z, &ground)) continue;

            const float growth = 0.45f * moisture + 0.55f * patch;
            float stem = (0.095f + 0.32f * growth) * (0.68f + 0.61f * UnitHash(seed + 632u));
            if (NearBankEvent(x, z)) stem *= 0.72f;
            const float radius = 0.13f + 0.064f * growth + 0.065f * UnitHash(seed + 573u);
            MapMeadowPlacement tuft = VillageTuft(ground, stem, radius, seed);
            tuft.rotationDeg = 42.0f + 105.0f * sinf(0.34f * x + 0.19f * z)
                             + 80.0f * patch + (tuft.rotationDeg - 180.0f) * 0.43f;
            int slot = accepted++;
            if (slot >= capacity) slot = (int)(UnitHash(seed + 1371u) * accepted);
            if (slot < capacity) grass[slot] = tuft;
        }
    }
    return accepted < capacity ? accepted : capacity;
}

static void CreateVillageFlora(void)
{
    // Seven blades per tuft stay below the 256 x 8192 canonical atlas limit.
    enum { GRASS_LIMIT = 285000, REED_LIMIT = 740, SHRUB_LIMIT = 128 };
    MapMeadowPlacement *grass = MemAlloc(GRASS_LIMIT * sizeof(*grass));
    MapMeadowPlacement *reeds = MemAlloc(REED_LIMIT * sizeof(*reeds));
    MapShrubPlacement *shrubs = MemAlloc(SHRUB_LIMIT * sizeof(*shrubs));
    const int grassCount = PlaceVillageGrass(grass, GRASS_LIMIT);
    int reedCount = 0;
    int shrubCount = 0;

    if (reeds) {
        for (int i = 0; i < REED_LIMIT; ++i) {
            const uint32_t seed = (uint32_t)(69007 + i * 13);
            float x, z;
            if (i < 590) {
                z = -96.0f + 178.0f * UnitHash(seed);
                x = RiverBank(z) + 2.33f + 5.2f * UnitHash(seed + 815u);
                if (NearBankEvent(x, z) || sinf(z * 0.26f) + 0.42f * sinf(z * 0.87f) < -0.43f) continue;
            } else {
                x = -60.0f + 38.0f * UnitHash(seed);
                z = StreamZ(x) + (i % 2 == 0 ? 1 : -1) * (1.25f + 1.8f * UnitHash(seed + 815u));
            }
            if (!VillageFoliageClear(x, z, 0.19f)) continue;
            Vector3 ground;
            if (!SampleFertileGround(x, z, &ground)) continue;
            reeds[reedCount++] = VillageTuft(ground, 0.63f + 0.69f * UnitHash(seed + 57u), 0.21f + 0.18f * UnitHash(seed + 423u), seed);
        }
    }

    if (shrubs) {
        for (int i = 0; i < 550 && shrubCount < SHRUB_LIMIT; ++i) {
            const uint32_t seed = (uint32_t)(80707 + i * 17);
            const float x = -62.0f + 127.0f * UnitHash(seed);
            const float z = -89.0f + 159.0f * UnitHash(seed + 19u);
            const bool hill = x < -20.0f && z < -47.0f;
            const bool river = x < RiverBank(z) + 15.0f;
            const bool hedge = InYard(x, z, 22.0f, 49.0f, 27.0f, 11.0f) || InYard(x, z, 58.0f, 25.0f, 13.0f, 23.0f);
            if ((!hill && !river && !hedge) || NearBankEvent(x, z) || !VillageFoliageClear(x, z, 0.86f)) continue;
            Vector3 ground;
            if (!SampleFertileGround(x, z, &ground)) continue;
            const bool pandanProxy = river && (i % 3 == 0);
            const float scale = 0.39f + 0.34f * UnitHash(seed + 76u);
            shrubs[shrubCount++] = (MapShrubPlacement){
                .position = ground,
                .scaleXZ = scale,
                .scaleY = scale * (pandanProxy ? 1.27f : 0.95f),
                .rotationDeg = UnitHash(seed + 137u) * 360.0f,
                .phase = UnitHash(seed + 876u),
                .foliageTint = ColorLerp((Color){193, 187, 136, 255}, (Color){134, 175, 143, 255},
                                         VillageMoisture(x, z)),
                .accentTint = {171, 186, 137, 255},
                .archetype = pandanProxy ? MAP_SHRUB_ARID_AGAVE : MAP_SHRUB_MEADOW_ELDERBERRY,
            };
        }
    }

    s_flora = MapProp_CreateFloraSystem(grass, grassCount, reeds, reedCount, NULL, NULL, 0, (MapFloraStyle){
        .grassRootColor = {37, 49, 25, 255},
        .grassTipColor = {83, 105, 42, 255},
        .bladesPerClump = 7,
        .bladeSegments = 4,
        .bladeWidthScale = 0.071f,
        .grassGrowthForm = MAP_MEADOW_GROWTH_FINE_GRASS,
        .lodDistance = 38.0f,
        .midLodDistance = 26.0f,
        .drawDistance = 118.0f,
        .shadowDistance = 22.0f,
        .reedRootColor = {31, 45, 21, 255},
        .reedTipColor = {92, 110, 58, 255},
        .botanicalVariation = 0.78f,
        .enableCoLauPlumes = true,
        .coLauOnReeds = true,
        .coLauPlumeDensity = 0.68f,
        .coLauPlumeTint = {226, 225, 200, 255},
        .shrubPlacements = shrubs,
        .shrubCount = shrubCount,
        .shrubDrawDistance = 89.0f,
    });
    s_terrainGrain = CreateTerrainGrain(grass, s_flora.valleyGrassCount);
    MemFree(grass);
    MemFree(reeds);
    MemFree(shrubs);
    TraceLog(LOG_INFO, "LAM_KINH_FLORA: grass=%d reeds=%d shrubs=%d", s_flora.valleyGrassCount, s_flora.reedCount, s_flora.shrubCount);
}

enum { RICE_ROWS = 16, RICE_COLUMNS = 44, RICE_FIELDS = 6 };

static float RiceFieldStart(int field)
{
    return -54.0f + 22.2f * field;
}

// The approach crosses one parcel and grazes its neighbour. Find both
// shoulders once per column and fit the rows between them. The road
// distance is 1-Lipschitz, so a half-column jitter allowance at the
// centre protects both ends of the planting interval.
static float RiceRowBoundary(float x, float edge, float inward)
{
    const float margin = 0.45f + 0.095f;
    float lo = edge;
    if (VillageRoadClearance(x, lo) >= margin) return lo;
    float hi = lo + inward;
    for (int i = 0; i < 10; ++i) {
        const float mid = 0.5f * (lo + hi);
        if (VillageRoadClearance(x, mid) < margin) lo = mid;
        else hi = mid;
    }
    return hi;
}

static int PlaceRice(MapMeadowPlacement *rice)
{
    int count = 0;
    for (int field = 0; field < RICE_FIELDS; ++field) {
        const float maturity = UnitHash(7201u + (uint32_t)field);
        float first[RICE_COLUMNS], last[RICE_COLUMNS];
        for (int c = 0; c < RICE_COLUMNS; ++c) {
            const float x = 76.5f + 0.91f * c + 0.095f;
            first[c] = RiceRowBoundary(x, RiceFieldStart(field) + 2.6f, 8.0f);
            last[c] = RiceRowBoundary(x, RiceFieldStart(field) + 20.05f, -8.0f) - 0.45f;
        }
        for (int r = 0; r < RICE_ROWS; ++r) {
            for (int c = 0; c < RICE_COLUMNS; ++c) {
                const uint32_t seed = (uint32_t)(field * 769 + r * RICE_COLUMNS + c + 85104);
                if (UnitHash(seed) < 0.08f) continue;
                const float x = 76.5f + 0.91f * c + 0.19f * UnitHash(seed + 315u);
                const float row = Lerp(first[c], last[c], (float)r / (RICE_ROWS - 1));
                const float z = row + 0.21f * UnitHash(seed + 189u) + 0.12f * (1.0f + sinf(0.34f * x + field));
                const float growth = 0.40f * maturity + 0.60f * UnitHash(seed + 175u);
                rice[count++] = VillageTuft(Grounded(x, z), 0.43f + 0.12f * growth, 0.19f, seed);
            }
        }
    }
    return count;
}

static void CreateRice(void)
{
    MapMeadowPlacement *rice = MemAlloc(RICE_ROWS * RICE_COLUMNS * RICE_FIELDS * sizeof(*rice));
    if (!rice) return;
    const int count = PlaceRice(rice);
    s_rice = MapProp_CreateMeadow(rice, count, (MapMeadowStyle){
        .rootColor = {44, 52, 28, 255},
        .tipColor = {111, 124, 62, 255},
        .useReedPalette = true,
        .bladesPerClump = 4,
        .bladeSegments = 3,
        .bladeWidthScale = 0.11f,
        .chunkSize = 12.0f,
        .lodDistance = 29.0f,
        .midLodDistance = 17.0f,
        .drawDistance = 118.0f,
        .shadowDistance = 28.0f,
        .growthForm = MAP_MEADOW_GROWTH_REED,
        .botanicalVariation = 0.40f,
    });
    TraceLog(LOG_INFO, "LAM_KINH_RICE: roots=%d", count);
    MemFree(rice);
}

static void CreateVillageStone(void)
{
    s_villageRocks = MapProp_CreateRockSystem("assets/textures/rocks/limestone_diffuse.png",
                                            "assets/textures/rocks/limestone_normal.png",
                                            "assets/textures/rocks/limestone_roughness.png", 108);
    const int count = (int)(sizeof(kVillageRocks) / sizeof(kVillageRocks[0]));
    for (int i = 0; i < count; ++i) {
        const Vector3 marker = kVillageRocks[i];
        const float size = marker.y;
        const MapRockArchetype type = i < 6 ? MAP_ROCK_LIMESTONE : MAP_ROCK_RIVER_STONE;
        Vector3 position = Grounded(marker.x, marker.z);
        position.y -= 0.12f * size;
        MapProp_AddRockItem(&s_villageRocks, position, size, size * 0.63f, 83.0f * i, type);
    }
    for (int i = 0; i < 92; ++i) {
        const uint32_t seed = (uint32_t)(92645 + i * 19);
        const float x = -62.0f + 42.0f * UnitHash(seed);
        const float z = i < 51 ? StreamZ(x) + (UnitHash(seed + 189u) - 0.5f) * 3.7f : -79.0f + 15.0f * UnitHash(seed + 189u);
        const float radius = 0.07f + 0.26f * UnitHash(seed + 1786u);
        MapProp_AddRockItem(&s_villageRocks, Grounded(x, z), radius, radius * 0.45f, 51.0f * i, MAP_ROCK_RIVER_STONE);
    }
}

static void CreateVillageDebris(void)
{
    enum { DEBRIS_SAMPLES = 760 };
    MapDebrisPlacement *debris = MemAlloc(DEBRIS_SAMPLES * sizeof(*debris));
    if (!debris) return;
    int count = 0;
    for (int i = 0; i < DEBRIS_SAMPLES; ++i) {
        const uint32_t seed = (uint32_t)(5407 + i * 37);
        const bool bank = (i % 2 == 0);
        const float z = bank ? -81.0f + 167.0f * UnitHash(seed) : -88.0f + 151.0f * UnitHash(seed);
        const float x = bank ? RiverBank(z) + 2.9f + 5.9f * UnitHash(seed + 67u) : -55.0f + 120.0f * UnitHash(seed + 67u);
        Vector3 ground;
        if (!SampleFertileGround(x, z, &ground)) continue;
        ground.y += 0.025f;
        debris[count++] = (MapDebrisPlacement){
            .position = ground,
            .rotationDeg = UnitHash(seed + 178u) * 360.0f,
            .scale = 0.64f + 0.63f * UnitHash(seed + 924u),
            .color = bank ? (Color){161, 159, 128, 255} : (Color){154, 136, 82, 255},
            .type = bank ? MAP_DEBRIS_PEBBLE : (i % 3 == 0 ? MAP_DEBRIS_TWIG : MAP_DEBRIS_LEAF),
        };
    }
    s_groundDebris = MapProp_CreateDebrisSystem(debris, count, NULL, (Vector3){0}, 58.0f);
    MemFree(debris);
}
