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

// Density budget for Lam Kinh vegetation (village meadow + regional foliage
// grid). 1.0 = authored density; spacing scales by 1/sqrt(density) so tuft
// count scales ~linearly. Village count stays capped by GRASS_LIMIT (atlas
// ceiling), so >1.0 only redistributes tufts; <1.0 relieves reservoir thinning.
static float LamKinhDensityScale(void)
{
    const char *env = getenv("WUXING_LAMKINH_DENSITY");
    float d = env ? atof(env) : 1.0f;
    if (!(d > 0.0f)) d = 1.0f;
    return d < 0.25f ? 0.25f : (d > 2.0f ? 2.0f : d);
}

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
        InYard(x, z, -40.0f, -60.0f, 5.5f + clearance, 6.0f + clearance) ||
        InYard(x, z, -32.0f, -11.5f, 11.2f + clearance, 10.6f + clearance) ||
        InYard(x, z, 40.5f, -8.5f, 11.8f + clearance, 11.2f + clearance) ||
        InYard(x, z, 43.0f, 1.7f, 14.6f + clearance, 4.6f + clearance) ||
        InYard(x, z, 56.5f, -21.5f, 14.5f + clearance, 11.5f + clearance) ||
        InYard(x, z, 44.5f, -33.0f, 13.0f + clearance, 11.0f + clearance) ||
        InYard(x, z, 51.8f, 37.5f, 13.5f + clearance, 10.5f + clearance) ||
        InYard(x, z, 63.0f, 33.5f, 12.0f + clearance, 11.5f + clearance) ||
        InYard(x, z, -14.5f, 15.6f, 11.4f + clearance, 10.2f + clearance) ||
        InYard(x, z, -30.0f, 24.4f, 12.6f + clearance, 10.8f + clearance) ||
        InYard(x, z, -34.5f, 9.5f, 10.8f + clearance, 10.2f + clearance) ||
        InYard(x, z, -4.5f, 3.0f, 13.4f + clearance, 10.4f + clearance) ||
        InYard(x, z, -11.4f, -1.6f, 6.4f + clearance, 6.4f + clearance) ||
        InYard(x, z, 24.5f, 4.5f, 6.2f + clearance, 5.2f + clearance) ||
        InYard(x, z, -69.5f, -59.5f, 9.5f + clearance, 13.0f + clearance)) return false;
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
        {-32.0f, -10.0f, 7.2f, 5.2f}, {40.5f, -10.5f, 8.4f, 5.2f},
        {56.0f, -24.0f, 8.6f, 5.6f}, {44.5f, -34.5f, 8.0f, 5.2f},
        {50.0f, 38.0f, 7.4f, 5.2f}, {63.0f, 34.5f, 7.8f, 5.0f},
        {-14.5f, 14.2f, 7.4f, 5.0f}, {-30.0f, 26.0f, 8.2f, 5.4f},
        {-34.5f, 9.5f, 7.0f, 4.9f},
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
    // Squared-radius rejects are exact: each Smooth term is precisely 0 once
    // d >= radius * 1.12, so skipping far influences changes nothing.
    for (size_t i = 0; i < sizeof(kBroadleafPosition) / sizeof(kBroadleafPosition[0]); ++i) {
        const float dx = x - kBroadleafPosition[i].x;
        const float dz = z - kBroadleafPosition[i].y;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= 31.36f) continue; // (5.0 * 1.12)^2
        const float d = sqrtf(d2);
        density += 0.34f * (1.0f - Smooth(0.55f, 1.12f, d / 5.0f));
    }
    for (size_t i = 0; i < sizeof(kBambooGroves) / sizeof(kBambooGroves[0]); ++i) {
        const float dx = x - kBambooGroves[i].x;
        const float dz = z - kBambooGroves[i].y;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= 8.480944f) continue; // (2.6 * 1.12)^2
        const float d = sqrtf(d2);
        density += 0.26f * (1.0f - Smooth(0.55f, 1.12f, d / 2.6f));
    }
    static const float landmarks[][3] = {{2.0f, -18.8f, 6.0f}, {-60.6f, -35.3f, 5.0f}, {-52.1f, -75.0f, 3.5f}};
    for (size_t i = 0; i < sizeof(landmarks) / sizeof(landmarks[0]); ++i) {
        const float dx = x - landmarks[i][0];
        const float dz = z - landmarks[i][1];
        const float reach = landmarks[i][2] * 1.12f;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= reach * reach) continue;
        const float d = sqrtf(d2);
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

// Local land use only. The toolkit samples, budgets and shapes the meadow.
static float VillageGrassCover(float x, float z, void *userData)
{
    (void)userData;
    if (x < RiverBank(z) || InYard(x, z, 73.5f, 16.0f, 7.5f, 153.0f)) return 0.0f;
    if (!VillageFoliageClear(x, z, 0.30f) &&
        (!VillageInDripRing(x, z) || VillageRoadClearance(x, z) < 0.30f)) return 0.0f;
    const float density = VillageGrassDensity(x, z, VillageMoisture(x, z));
    return MapFlora_MeadowCover(x, z, density)
         * (1.0f - 0.97f * VillageStreamMask(x, z));
}

static float VillageGrassMoisture(float x, float z, void *userData)
{
    (void)userData;
    return VillageMoisture(x, z);
}

// Give open patches a lower layer. Keep the same exclusion mask and leave
// saturated clumps alone. Taper at the stream instead of filling the ford.
static float VillageUnderstoreyCover(float x, float z, void *userData)
{
    const float cover = VillageGrassCover(x, z, userData);
    if (cover <= 0.0f || VillageStreamMask(x, z) >= 0.95f) return 0.0f;
    return Smooth(0.04f, 0.15f, cover) * Clamp(0.90f - cover, 0.0f, 0.62f);
}

static float VillageGrassHeightScale(float x, float z, void *userData)
{
    (void)userData;
    return NearBankEvent(x, z) ? 0.72f : 1.0f;
}

static bool VillageFlowerExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    return InYard(x, z, -60.0f, -26.0f, 5.0f, 4.0f) || VillageStreamMask(x, z) > 0.18f ||
           !VillageFoliageClear(x, z, 0.42f);
}

static void CreateVillageFlora(void)
{
    // Seven blades per tuft stay below the 256 x 8192 canonical atlas limit.
    enum { GRASS_LIMIT = 285000, REED_LIMIT = 740, SHRUB_LIMIT = 128 };
    MapMeadowPlacement *grass = MemAlloc(GRASS_LIMIT * sizeof(*grass));
    MapMeadowPlacement *reeds = MemAlloc(REED_LIMIT * sizeof(*reeds));
    MapShrubPlacement *shrubs = MemAlloc(SHRUB_LIMIT * sizeof(*shrubs));
    const float density = LamKinhDensityScale();
    if (density > 1.15f)
        TraceLog(LOG_WARNING, "LAM_KINH_FLORA: density=%.2f exceeds atlas headroom; village tufts stay capped at %d (reservoir thinning increases)", density, GRASS_LIMIT);
    MapFloraMeadowConfig meadow = {
        .minBounds = {-94.0f, -93.0f}, .maxBounds = {71.6f, 100.2f},
        .spacing = 0.247f / sqrtf(density),
        .densityFn = VillageGrassCover,
        .moistureFn = VillageGrassMoisture,
        .heightScaleFn = VillageGrassHeightScale,
        .sampleGround = SampleFertileGround,
    };
    int grassCount = MapFlora_GenerateMeadowPlacements(grass, GRASS_LIMIT, NULL, (Vector3){0}, meadow);
    // Fringing grass along all 7 E-W and 3 N-S rice paddy earthen dikes (bờ ruộng)
    if (grass) {
        const float dikeTopY = YARD_Y + 0.08f;
        for (int field = 0; field <= 6 && grassCount < GRASS_LIMIT; ++field) {
            const float zBase = -54.0f + 22.2f * field;
            for (int s = 0; s < 120 && grassCount < GRASS_LIMIT; ++s) {
                const uint32_t seed = 91003u + (uint32_t)(field * 997 + s * 31);
                const float x = 76.0f + 40.5f * ((float)s / 119.0f) + 0.18f * (UnitHash(seed) - 0.5f);
                const float zCenter = zBase + 0.10f * sinf(x * 0.42f + field);
                if (VillageRoadClearance(x, zCenter) < 1.65f) continue;
                for (int side = -1; side <= 1 && grassCount < GRASS_LIMIT; side += 2) {
                    const float z = zCenter + (float)side * (0.28f + 0.20f * UnitHash(seed + (uint32_t)(side + 3) * 19u));
                    const float h = 0.16f + 0.26f * UnitHash(seed + (uint32_t)(side + 5) * 43u);
                    const float r = 0.16f + 0.12f * UnitHash(seed + (uint32_t)(side + 7) * 71u);
                    grass[grassCount++] = VillageTuft((Vector3){x, dikeTopY, z}, h, r, seed + (uint32_t)(side + 2));
                }
            }
        }
        static const float nsX[3] = {76.2f, 96.2f, 116.2f};
        for (int col = 0; col < 3 && grassCount < GRASS_LIMIT; ++col) {
            for (int s = 0; s < 180 && grassCount < GRASS_LIMIT; ++s) {
                const uint32_t seed = 98017u + (uint32_t)(col * 1511 + s * 37);
                const float z = -54.0f + 133.2f * ((float)s / 179.0f) + 0.22f * (UnitHash(seed) - 0.5f);
                const float xCenter = nsX[col] + 0.09f * sinf(z * 0.36f + col * 2.1f);
                if (VillageRoadClearance(xCenter, z) < 1.75f) continue;
                for (int side = -1; side <= 1 && grassCount < GRASS_LIMIT; side += 2) {
                    const float x = xCenter + (float)side * (0.28f + 0.20f * UnitHash(seed + (uint32_t)(side + 3) * 23u));
                    const float h = 0.16f + 0.26f * UnitHash(seed + (uint32_t)(side + 5) * 53u);
                    const float r = 0.16f + 0.12f * UnitHash(seed + (uint32_t)(side + 7) * 79u);
                    grass[grassCount++] = VillageTuft((Vector3){x, dikeTopY, z}, h, r, seed + (uint32_t)(side + 2));
                }
            }
        }
    }
    // Append after the dikes so neither their budget nor existing root IDs
    // change. The sampler distributes any oversubscription across the valley.
    const char *mode = getenv("WUXING_BAI_DAU_MEADOW");
    const bool baseline = mode && strcmp(mode, "baseline") == 0;
    const bool fullCurves = mode && strcmp(mode, "full") == 0;
    if (grass && !baseline && grassCount < GRASS_LIMIT) {
        meadow.seed = 0xbad517u;
        meadow.spacing = 0.398f / sqrtf(density);
        meadow.densityFn = VillageUnderstoreyCover;
        grassCount += MapFlora_GenerateMeadowPlacements(grass + grassCount, GRASS_LIMIT - grassCount,
                                                        NULL, (Vector3){0}, meadow);
    }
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
        .wildflowers = {
            .seed = 0x7541u,
            .species = {MAP_FLOWER_SPECIES_TUYET_LIEN, MAP_FLOWER_SPECIES_KIM_CUC,
                        MAP_FLOWER_SPECIES_U_LAN, MAP_FLOWER_SPECIES_HUAN_Y},
            .exclude = VillageFlowerExcluded,
        },
        .grassRootColor = {34, 42, 28, 255},
        .grassTipColor = {80, 91, 57, 255},
        .bladesPerClump = 7,
        .bladeSegments = 4,
        .bladeWidthScale = 0.12f,
        .grassGrowthForm = MAP_MEADOW_GROWTH_GRASS,
        .fullCurveDistance = (baseline || fullCurves) ? 0.0f : 9.0f,
        .packedAtlas = true,
        .noFocalLod = true,
        .lodDistance = 38.0f,
        .midLodDistance = 26.0f,
        .drawDistance = 118.0f,
        .shadowDistance = 22.0f,
        .reedRootColor = {31, 45, 21, 255},
        .reedTipColor = {92, 110, 58, 255},
        .botanicalVariation = 0.48f,
        .enableCoLauPlumes = true,
        .coLauOnReeds = true,
        .coLauPlumeDensity = 0.68f,
        .coLauPlumeTint = {226, 225, 200, 255},
        .shrubPlacements = shrubs,
        .shrubCount = shrubCount,
        .shrubDrawDistance = 89.0f,
        .minBladeHeight = 0.13f,
        .maxBladeHeight = 0.60f,
        .minBladeWidth = 0.0085f,
        .maxBladeWidth = 0.017f,
        .clumpHeightVariation = 1.05f,
    });
    s_terrainGrain = CreateTerrainGrain(grass, s_flora.valleyGrassCount);
    MemFree(grass);
    MemFree(reeds);
    MemFree(shrubs);
    TraceLog(LOG_INFO, "LAM_KINH_FLORA: grass=%d reeds=%d shrubs=%d", s_flora.valleyGrassCount, s_flora.reedCount, s_flora.shrubCount);
}

enum { RICE_ROWS = 28, RICE_COLUMNS = 68, RICE_FIELDS = 6 };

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
            const float x = 77.1f + 0.575f * c;
            first[c] = RiceRowBoundary(x, RiceFieldStart(field) + 1.25f, 8.0f);
            last[c] = RiceRowBoundary(x, RiceFieldStart(field) + 20.95f, -8.0f) - 0.30f;
        }
        for (int r = 0; r < RICE_ROWS; ++r) {
            for (int c = 0; c < RICE_COLUMNS; ++c) {
                const uint32_t seed = (uint32_t)(field * 769 + r * RICE_COLUMNS + c + 85104);
                if (UnitHash(seed) < 0.04f) continue;
                const float x = 77.1f + 0.575f * c + 0.12f * UnitHash(seed + 315u);
                // Keep clean margins around the central N-S cross dike (x = 96.2) and perimeter dikes
                if (fabsf(x - 96.2f) < 1.05f || x < 77.0f || x > 115.3f) continue;
                const float row = Lerp(first[c], last[c], (float)r / (RICE_ROWS - 1));
                const float z = row + 0.12f * UnitHash(seed + 189u) + 0.06f * (1.0f + sinf(0.34f * x + field));
                const float growth = 0.40f * maturity + 0.60f * UnitHash(seed + 175u);
                rice[count++] = VillageTuft(Grounded(x, z), 0.80f + 0.24f * growth, 0.28f, seed);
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
        .rootColor = {28, 72, 22, 255},
        .tipColor = {124, 188, 54, 255},
        .useReedPalette = true,
        .bladesPerClump = 7,
        .bladeSegments = 4,
        .bladeWidthScale = 0.17f,
        .chunkSize = 12.0f,
        .lodDistance = 46.0f,
        .midLodDistance = 26.0f,
        .drawDistance = 130.0f,
        .shadowDistance = 28.0f,
        .growthForm = MAP_MEADOW_GROWTH_REED,
        .botanicalVariation = 0.28f,
        .minBladeHeight = 0.68f,
        .maxBladeHeight = 1.08f,
        .minBladeWidth = 0.013f,
        .maxBladeWidth = 0.024f,
        .clumpHeightVariation = 0.36f,
    });
    TraceLog(LOG_INFO, "LAM_KINH_RICE: roots=%d", count);
    MemFree(rice);
}

static void CreateVillageStone(void)
{
    const int count = (int)(sizeof(kVillageRocks) / sizeof(kVillageRocks[0]));
    s_villageRocks = MapProp_CreateRockSystem("assets/textures/rocks/limestone_diffuse.png",
                                            "assets/textures/rocks/limestone_normal.png",
                                            "assets/textures/rocks/limestone_roughness.png", count);
    for (int i = 0; i < count; ++i) {
        const Vector3 marker = kVillageRocks[i];
        const float size = marker.y;
        const MapRockArchetype type = i < 6 ? MAP_ROCK_LIMESTONE : MAP_ROCK_RIVER_STONE;
        Vector3 position = Grounded(marker.x, marker.z);
        position.y -= 0.12f * size;
        MapProp_AddRockItem(&s_villageRocks, position, size, size * 0.63f, 83.0f * i, type);
    }
}

// The village supplies its own grid sampler and depositional zones. The
// toolkit fits and shades each piece exactly as it does on DEM landscapes.
static bool VillageDebrisSurface(float x, float z, Vector3 *point, Vector3 *normal)
{
    return SampleGroundSurfaceLamKinhMap(x,z,point,normal) && point->y > WATER_Y + 0.04f;
}

static void CreateVillageDebris(void)
{
    enum { BED = 420, BANK = 480, LITTER = 1400 };
    MapDebrisPlacement *items = MemAlloc((BED + BANK + LITTER)*sizeof(*items));
    if (!items) return;
    int count = 0;
    for (int i = 0; i < BED + BANK + LITTER; ++i) {
        const uint32_t seed = (uint32_t)(5407 + i*37);
        const float u = UnitHash(seed), v = UnitHash(seed+67);
        float x, z;
        MapDebrisPlacement p = {.rotationDeg = 360*UnitHash(seed+178),
                                .scale = 0.62f + 0.69f*UnitHash(seed+924)};
        if (i < BED) {
            x = -62 + 44*u;
            z = StreamZ(x) + (v-0.5f)*3.9f;
            p.type = MAP_DEBRIS_PEBBLE;
            // A few water-worn cobbles among lighter gravel and chips.
            if (UnitHash(seed+237) < 0.21f) p.scale *= 2.7f;
        } else if (i < BED + BANK) {
            z = -81 + 167*u;
            x = RiverBank(z) + 2.4f + 5.9f*v;
            p.type = v > 0.72f && i%3 == 0 ? MAP_DEBRIS_MOSS : MAP_DEBRIS_PEBBLE;
        } else {
            if (i%2) {
                // Leaf litter accumulates on the shoulders of the bamboo paths.
                const Path path = kPaths[4 + (i/2)%3];
                float dx = path.b.x-path.a.x, dz = path.b.y-path.a.y;
                float offset = (i%4 == 1 ? 1 : -1)*(path.halfWidth + 1.07f*v - 0.68f)/hypotf(dx,dz);
                x = path.a.x + dx*u - dz*offset;
                z = path.a.y + dz*u + dx*offset;
            } else {
                x = -55 + 120*u;
                z = -88 + 151*v;
            }
            if (!VillageFoliageClear(x,z,-0.69f) || NearBankEvent(x,z)) continue;
            p.type = UnitHash(seed+357) < 0.17f ? MAP_DEBRIS_TWIG : MAP_DEBRIS_LEAF;
            if (p.type == MAP_DEBRIS_LEAF && UnitHash(seed+710) < 0.27f)
                p.color = (Color){137,142,70,255};
        }
        p.position = (Vector3){x,0,z};
        items[count++] = p;
    }
    s_groundDebris = MapProp_CreateDebrisSystemEx(items,count,(MapDebrisConfig){
        .sampleSurface = VillageDebrisSurface, .style = MAP_DEBRIS_RIVER,
        .scatterChips = true, .drawDistance = 58});
    MemFree(items);
}
