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

static bool VillageFoliageClear(float x, float z, float clearance)
{
    if (InYard(x, z, 52.8f, 20.0f, 16.0f + clearance, 13.4f + clearance) ||
        InYard(x, z, 17.0f, -16.5f, 33.5f + clearance, 29.0f + clearance) ||
        InYard(x, z, -7.0f, -39.0f, 15.0f + clearance, 13.2f + clearance) ||
        InYard(x, z, 21.8f, 34.5f, 20.0f + clearance, 14.7f + clearance) ||
        InYard(x, z, 18.0f, 42.5f, 15.0f + clearance, 6.5f + clearance) ||
        InYard(x, z, -40.0f, -60.0f, 5.5f + clearance, 6.0f + clearance)) return false;
    const Vector2 p = {x, z};
    for (size_t i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); ++i) {
        const Path *path = kPaths + i;
        if (PointSegmentDistance(p, path->a, path->b) < path->halfWidth + clearance) return false;
    }
    return true;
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

static void CreateVillageFlora(void)
{
    enum { GRASS_LIMIT = 22000, REED_LIMIT = 740, SHRUB_LIMIT = 128 };
    MapMeadowPlacement *grass = MemAlloc(GRASS_LIMIT * sizeof(*grass));
    MapMeadowPlacement *reeds = MemAlloc(REED_LIMIT * sizeof(*reeds));
    MapShrubPlacement *shrubs = MemAlloc(SHRUB_LIMIT * sizeof(*shrubs));
    int grassCount = 0;
    int reedCount = 0;
    int shrubCount = 0;

    if (grass) {
        const float spacing = 0.84f;
        for (int row = 0; row < 219 && grassCount < GRASS_LIMIT; ++row) {
            for (int col = 0; col < 171 && grassCount < GRASS_LIMIT; ++col) {
                const uint32_t seed = (uint32_t)(row * 373 + col + 953);
                const float x = -66.0f + spacing * (col + UnitHash(seed));
                const float z = -93.0f + spacing * (row + UnitHash(seed + 413u));
                if (!VillageFoliageClear(x, z, -0.17f) || InYard(x, z, 73.5f, 16.0f, 7.5f, 153.0f)) continue;
                const float patina = 0.61f + 0.24f * sinf(x * 0.47f - z * 0.17f) * cosf(z * 0.24f);
                if (UnitHash(seed + 987u) > patina) continue;
                Vector3 ground;
                if (!SampleFertileGround(x, z, &ground)) continue;
                const float lush = 0.5f + 0.5f * sinf(x * 0.19f + z * 0.14f) * cosf(z * 0.12f);
                const float stem = 0.25f + 0.08f * lush + 0.20f * UnitHash(seed + 632u);
                const float patchHeight = NearBankEvent(x, z) ? 0.78f : 1.0f;
                grass[grassCount++] = VillageTuft(ground, stem * patchHeight, 0.12f + 0.15f * UnitHash(seed + 573u), seed);
            }
        }
    }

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
                .foliageTint = {186, 205, 148, 255},
                .accentTint = {171, 186, 137, 255},
                .archetype = pandanProxy ? MAP_SHRUB_ARID_AGAVE : MAP_SHRUB_MEADOW_ELDERBERRY,
            };
        }
    }

    s_flora = MapProp_CreateFloraSystem(grass, grassCount, reeds, reedCount, NULL, NULL, 0, (MapFloraStyle){
        .grassRootColor = {44, 63, 32, 255},
        .grassTipColor = {105, 129, 69, 255},
        .bladesPerClump = 8,
        .bladeSegments = 4,
        .bladeWidthScale = 0.088f,
        .grassGrowthForm = MAP_MEADOW_GROWTH_XERIC_TUSSOCK,
        .lodDistance = 30.0f,
        .midLodDistance = 16.0f,
        .drawDistance = 108.0f,
        .shadowDistance = 19.0f,
        .reedRootColor = {37, 54, 24, 255},
        .reedTipColor = {133, 154, 78, 255},
        .botanicalVariation = 1.0f,
        .enableCoLauPlumes = true,
        .coLauOnReeds = true,
        .coLauPlumeDensity = 0.68f,
        .coLauPlumeTint = {226, 225, 200, 255},
        .shrubPlacements = shrubs,
        .shrubCount = shrubCount,
        .shrubDrawDistance = 89.0f,
    });
    MemFree(grass);
    MemFree(reeds);
    MemFree(shrubs);
    TraceLog(LOG_INFO, "LAM_KINH_FLORA: grass=%d reeds=%d shrubs=%d", s_flora.valleyGrassCount, s_flora.reedCount, s_flora.shrubCount);
}

static void CreateRice(void)
{
    enum { FIELD_ROWS = 16, ROW_PLANTS = 44, FIELD_COUNT = 6 };
    MapMeadowPlacement *rice = MemAlloc(FIELD_ROWS * ROW_PLANTS * FIELD_COUNT * sizeof(*rice));
    if (!rice) return;
    int count = 0;
    for (int field = 0; field < FIELD_COUNT; ++field) {
        const float z0 = -51.4f + 22.2f * field;
        for (int r = 0; r < FIELD_ROWS; ++r) {
            for (int c = 0; c < ROW_PLANTS; ++c) {
                const uint32_t seed = (uint32_t)(field * 769 + r * ROW_PLANTS + c + 85104);
                if (UnitHash(seed) < 0.08f) continue;
                const float x = 76.5f + 0.91f * c + 0.19f * UnitHash(seed + 315u);
                const float z = z0 + 1.05f * r + 0.21f * UnitHash(seed + 189u);
                const Vector3 ground = Grounded(x, z);
                rice[count++] = VillageTuft(ground, 0.43f + 0.12f * UnitHash(seed + 175u), 0.19f, seed);
            }
        }
    }
    s_rice = MapProp_CreateMeadow(rice, count, (MapMeadowStyle){
        .rootColor = {60, 72, 30, 255},
        .tipColor = {163, 178, 82, 255},
        .bladesPerClump = 4,
        .bladeSegments = 3,
        .bladeWidthScale = 0.11f,
        .chunkSize = 12.0f,
        .lodDistance = 29.0f,
        .midLodDistance = 17.0f,
        .drawDistance = 118.0f,
        .growthForm = MAP_MEADOW_GROWTH_REED,
        .botanicalVariation = 0.40f,
    });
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
