static const Vector2 kBambooGroves[] = {
    {-13, -44}, {-13, -52}, {-15, -56}, {-18, -60}, {-22, -63}, {-25, -66},
    {-31, -62}, {-36, -64}, {-32, -71}, {-34, -76}, {-39, -84}, {-48, -88},
    {-48, -57}, {-49, -61}, {-53, -67}, {-57, -66}, {-59, -71}, {-62, -76}, {-56, -86},
    {-50, -45}, {-44, -48}, {-42, -43}, {-39, -41}, {-37, -47}, {-31, -40},
    {6, 39}, {6, 49}, {9, 52}, {14, 50}, {16, 49}, {17, 54}, {20, 50}, {25, 52}, {30, 49},
    {-55, 49}, {-58, 57}, {-61, 64}, {-49, 63}, {-51, 69}, {-45, 55},
};

static const Vector3 kVillageRocks[] = {
    {-57.3f, 2.25f, -76.0f}, {-55.2f, 1.55f, -77.9f}, {-50.1f, 1.95f, -86.2f},
    {-47.4f, 1.85f, -66.8f}, {-53.5f, 1.75f, -67.1f}, {-44.4f, 1.50f, -86.0f},
    // Exposed limestone outcrops & crags along sculpted NW foothill ridges and spurs
    {-68.5f, 3.10f, -72.0f}, {-64.2f, 2.65f, -79.5f}, {-59.8f, 3.40f, -84.0f},
    {-73.5f, 2.45f, -64.5f}, {-78.0f, 2.85f, -69.5f}, {-61.5f, 2.15f, -68.5f},
    {-53.0f, 2.70f, -89.5f}, {-37.5f, 2.55f, -84.5f}, {-32.5f, 2.30f, -81.0f},
    {-66.0f, 2.20f, -87.0f}, {-72.0f, 2.10f, -78.5f}, {-42.0f, 2.10f, -72.5f},
    // Stream & riverbank water-worn river stones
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

static float VillageRectSignedDist(float x, float z, float cx, float cz, float width, float depth)
{
    const float qx = fabsf(x - cx) - width * 0.5f;
    const float qz = fabsf(z - cz) - depth * 0.5f;
    const float ox = fmaxf(qx, 0.0f);
    const float oz = fmaxf(qz, 0.0f);
    return hypotf(ox, oz) + fminf(fmaxf(qx, qz), 0.0f);
}

// Physical walls, steps and level paving slabs where grass must never pierce through.
static bool VillageHardStructureClear(float x, float z)
{
    return InYard(x, z, 20.0f, 33.0f, 11.4f, 9.4f) ||        // kHome walls
           InYard(x, z, 19.8f, 39.2f, 7.3f, 3.3f) ||         // kHome fired-brick patio
           InYard(x, z, -7.0f, -39.0f, 12.4f, 9.4f) ||       // kWorkshop walls
           InYard(x, z, -7.0f, -31.2f, 10.7f, 4.1f) ||       // kWorkshop fired-brick patio
           InYard(x, z, 17.0f, -25.0f, 14.1f, 9.9f) ||       // Đình platform
           InYard(x, z, 17.0f, -19.9f, 7.4f, 1.8f) ||        // Đình stairs
           InYard(x, z, 17.0f, -11.4f, 14.4f, 9.8f) ||       // Đình flagstone core (eroded rim allows moss/grass)
           InYard(x, z, 28.0f, -24.6f, 4.8f, 5.6f) ||        // Đình annex
           InYard(x, z, 24.5f, 4.5f, 4.6f, 3.2f) ||          // Festival stage floor
           InYard(x, z, 50.8f, 19.6f, 9.8f, 8.4f) ||         // Cake-yard brick paving
           InYard(x, z, 57.0f, 17.8f, 2.9f, 7.0f) ||         // Cake-yard annex
           InYard(x, z, 32.8f, 44.5f, 7.0f, 3.8f) ||         // Village gate paving core
           InYard(x, z, -11.4f, -1.6f, 4.8f, 4.8f) ||        // Pond pavilion paving
           InYard(x, z, -32.0f, -10.0f, 7.6f, 5.6f) ||       // Bà Lựu house
           InYard(x, z, 40.5f, -10.5f, 8.8f, 5.6f) ||        // Wine shop
           InYard(x, z, 43.0f, 1.7f, 13.8f, 3.6f) ||         // Market stalls
           InYard(x, z, 56.0f, -24.0f, 9.0f, 6.0f) ||        // Granary
           InYard(x, z, 44.5f, -34.5f, 8.4f, 5.6f) ||        // NE farmer
           InYard(x, z, 50.0f, 38.0f, 7.8f, 5.6f) ||         // Vinh house
           InYard(x, z, 63.0f, 34.5f, 8.2f, 5.4f) ||         // SE farmer
           InYard(x, z, -13.5f, 15.0f, 7.8f, 5.4f) ||        // West 1
           InYard(x, z, -28.5f, 28.5f, 8.8f, 5.8f) ||        // West 2
           InYard(x, z, -37.0f, 7.5f, 7.4f, 5.3f);           // West 3
}

// Minimum signed distance (m) outside all swept village yard rectangles.
static float VillageYardEdgeDist(float x, float z)
{
    static const float yards[][4] = {
        {52.8f, 20.0f, 16.0f, 13.4f},
        {17.0f, -16.5f, 33.5f, 29.0f},
        {-7.0f, -39.0f, 15.0f, 13.2f},
        {21.8f, 34.5f, 20.0f, 14.7f},
        {18.0f, 42.5f, 15.0f, 6.5f},
        {-40.0f, -60.0f, 5.5f, 6.0f},
        {-32.0f, -11.5f, 11.2f, 10.6f},
        {40.5f, -8.5f, 11.8f, 11.2f},
        {43.0f, 1.7f, 14.6f, 4.6f},
        {56.5f, -21.5f, 14.5f, 11.5f},
        {44.5f, -33.0f, 13.0f, 11.0f},
        {51.8f, 37.5f, 13.5f, 10.5f},
        {63.0f, 33.5f, 12.0f, 11.5f},
        {-13.5f, 16.4f, 11.4f, 10.2f},
        {-28.5f, 26.9f, 12.8f, 10.8f},
        {-37.0f, 7.5f, 10.8f, 10.2f},
        {-4.5f, 3.0f, 13.4f, 10.4f},
        {-11.4f, -1.6f, 6.4f, 6.4f},
        {24.5f, 4.5f, 6.2f, 5.2f},
        {-69.5f, -59.5f, 9.5f, 13.0f},
    };
    float best = 1.0e9f;
    for (size_t i = 0; i < sizeof(yards) / sizeof(yards[0]); ++i) {
        const float d = VillageRectSignedDist(x, z, yards[i][0], yards[i][1], yards[i][2], yards[i][3]);
        if (d < best) best = d;
    }
    return best;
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
        InYard(x, z, -13.5f, 16.4f, 11.4f + clearance, 10.2f + clearance) ||
        InYard(x, z, -28.5f, 26.9f, 12.8f + clearance, 10.8f + clearance) ||
        InYard(x, z, -37.0f, 7.5f, 10.8f + clearance, 10.2f + clearance) ||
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
        {-13.5f, 15.0f, 7.4f, 5.0f}, {-28.5f, 28.5f, 8.4f, 5.4f},
        {-37.0f, 7.5f, 7.0f, 4.9f},
    };
    // The annex drip line overlaps the home. Check every footprint before
    // allowing the yard override, including the step and threshold clearances.
    if (InYard(x, z, kHome.doorX, kHome.z + 0.5f * kHome.depth, kHome.doorWidth + 1.0f, 5.0f) ||
        InYard(x, z, kWorkshop.doorX, kWorkshop.z + 0.5f * kWorkshop.depth, kWorkshop.doorWidth + 1.0f, 5.0f) ||
        InYard(x, z, 19.8f, 39.2f, 7.4f, 3.4f) ||
        InYard(x, z, -7.0f, -31.2f, 10.8f, 4.2f) ||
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
    float density = 0.36f + 0.54f * moisture;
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

// Continuous noise-warped transition across roads, yards, riverbank, paddy rim,
// and dry stream bed so no bare/grass boundary ever reads as a straight cut.
static float VillageGrassEdgeFactor(float x, float z)
{
    const float verge = VillageRoadClearance(x, z);
    float edge = MapFlora_SoftEdgeFactor(verge - 0.30f, 2.35f, 0.90f, x, z);
    const bool drip = VillageInDripRing(x, z);
    if (!drip) {
        const float yardDist = VillageYardEdgeDist(x, z);
        edge *= MapFlora_SoftEdgeFactor(yardDist + 0.85f, 3.80f, 1.95f, x, z);
    }
    edge *= MapFlora_SoftEdgeFactor(x - RiverBank(z), 3.60f, 2.35f, x, z);
    if (z > -60.5f && z < 92.5f)
        edge *= MapFlora_SoftEdgeFactor(69.75f - x, 3.80f, 1.65f, x, z);
    // Feather village meadow outer box [-94..71.6] x [-93..100.2] softly into s_worldFoliage
    // so the village-to-region transition has zero rectangular 90-degree cutoff corner.
    edge *= MapFlora_SoftEdgeFactor(100.2f - z, 6.0f, 3.0f, x, z);
    edge *= MapFlora_SoftEdgeFactor(71.6f - x, 5.0f, 2.5f, x, z);
    edge *= MapFlora_SoftEdgeFactor(x + 94.0f, 5.0f, 2.5f, x, z);
    edge *= MapFlora_SoftEdgeFactor(z + 93.0f, 5.0f, 2.5f, x, z);
    edge *= 1.0f - 0.97f * VillageStreamMask(x, z);
    return Clamp(edge, 0.0f, 1.0f);
}

// Local land use only. The toolkit samples, budgets and shapes the meadow.
static float VillageGrassCover(float x, float z, void *userData)
{
    (void)userData;
    if (x < RiverBank(z) || InYard(x, z, 73.5f, 16.0f, 7.5f, 153.0f)) return 0.0f;
    if (VillageRoadClearance(x, z) < 0.30f || VillageHardStructureClear(x, z)) return 0.0f;
    const float edge = VillageGrassEdgeFactor(x, z);
    if (edge <= 0.004f) return 0.0f;
    const float density = VillageGrassDensity(x, z, VillageMoisture(x, z));
    return MapFlora_MeadowCover(x, z, density) * edge;
}

static float VillageGrassEdgeTaper(float x, float z, void *userData)
{
    (void)userData;
    const float edge = VillageGrassEdgeFactor(x, z);
    return 0.28f + 0.72f * sqrtf(edge);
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

static MapMeadowPlacement VillageTieredTuft(Vector3 position, float height, float radius,
                                            uint32_t seed, MapGrassTier tier)
{
    MapMeadowPlacement p = VillageTuft(position, height, radius, seed);
    p.tier = (unsigned char)tier;
    return p;
}

static float VillageCanopyInfluence(float x, float z)
{
    float canopy = 0.0f;
    for (size_t i = 0; i < sizeof(kBroadleafPosition) / sizeof(kBroadleafPosition[0]); ++i) {
        const float dx = x - kBroadleafPosition[i].x;
        const float dz = z - kBroadleafPosition[i].y;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= 31.36f) continue;
        canopy = fmaxf(canopy, 1.0f - Smooth(0.42f, 1.12f, sqrtf(d2) / 5.0f));
    }
    for (size_t i = 0; i < sizeof(kBambooGroves) / sizeof(kBambooGroves[0]); ++i) {
        const float dx = x - kBambooGroves[i].x;
        const float dz = z - kBambooGroves[i].y;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= 10.24f) continue;
        canopy = fmaxf(canopy, 0.92f * (1.0f - Smooth(0.35f, 1.15f, sqrtf(d2) / 2.8f)));
    }
    static const float landmarks[][3] = {{2.0f, -18.8f, 6.4f}, {-60.6f, -35.3f, 5.4f}, {-52.1f, -75.0f, 3.8f}};
    for (size_t i = 0; i < sizeof(landmarks) / sizeof(landmarks[0]); ++i) {
        const float dx = x - landmarks[i][0];
        const float dz = z - landmarks[i][1];
        const float reach = landmarks[i][2] * 1.12f;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= reach * reach) continue;
        canopy = fmaxf(canopy, 1.0f - Smooth(0.40f, 1.12f, sqrtf(d2) / landmarks[i][2]));
    }
    return Clamp(canopy, 0.0f, 1.0f);
}

// 3-tier ecological classifier for Bãi Dâu with smooth organic transition feathering:
//   SHORT  (0.08-0.21 m): trampled road/path verges, swept courtyard margins, sunny dry glades & duel bank
//   MEDIUM (0.24-0.52 m): pastoral open meadows, village clearings & mid-slopes (mediates short <-> tall)
//   TALL   (0.54-0.96 m): moist riverbank/stream corridors, tree/bamboo drip rings, house eaves & fertile swales
static MapGrassTier VillageGrassTier(float x, float z, float moisture, float edgeFactor, void *userData)
{
    (void)userData;
    const float edgeWarp = MapFlora_EdgeNoise(x * 0.55f, z * 0.55f);
    const float macroColony = 0.5f + 0.5f * (sinf(x * 0.085f + z * 0.062f + 0.9f * cosf(z * 0.13f - x * 0.07f)) * 0.62f +
                                             cosf(z * 0.11f - x * 0.095f + 1.4f) * 0.38f);
    const float microPatch = MapFlora_MeadowPatch(x * 0.68f + 5.2f, z * 0.64f - 3.7f);
    const uint32_t hSeed = ((uint32_t)(int32_t)floorf(x * 41.3f) * 73856093u) ^
                           ((uint32_t)(int32_t)floorf(z * 59.7f) * 19349663u) ^ 0x4b1d7u;
    const float dice = UnitHash(hSeed);

    const float verge = VillageRoadClearance(x, z);
    const bool drip = VillageInDripRing(x, z);
    const float yardDist = VillageYardEdgeDist(x, z);
    const float bankDist = x - RiverBank(z);

    // 1. Short-turf ecological affinity: trampled verges, swept yards, sparse outer fringes,
    //    damp immediate shoreline apron (water -> wet mud -> short grass -> mid meadow), dry glades.
    if (NearBankEvent(x, z)) return MAP_GRASS_TIER_SHORT;
    float shortWeight = 0.0f;
    shortWeight = fmaxf(shortWeight, 1.0f - Smooth(1.10f, 3.05f, verge - 0.65f * edgeWarp));
    if (!drip)
        shortWeight = fmaxf(shortWeight, 1.0f - Smooth(1.35f, 3.85f, yardDist - 0.85f * edgeWarp));
    shortWeight = fmaxf(shortWeight, 1.0f - Smooth(0.24f, 0.52f, edgeFactor - 0.08f * edgeWarp));
    // Organic shoreline short-grass transition apron (replaces abrupt tall wall along river edge)
    const float shoreShort = 1.0f - Smooth(1.35f, 4.10f, bankDist - 1.35f * edgeWarp);
    shortWeight = fmaxf(shortWeight, shoreShort * 0.92f);
    if (moisture < 0.36f && macroColony < 0.42f)
        shortWeight = fmaxf(shortWeight, Smooth(0.36f, 0.22f, moisture) * Smooth(0.42f, 0.20f, macroColony) * 0.88f);
    if (moisture < 0.44f && microPatch > 0.68f && macroColony < 0.56f)
        shortWeight = fmaxf(shortWeight, Smooth(0.68f, 0.86f, microPatch) * 0.72f);

    // 2. Tall-wild-grass ecological affinity: broken into natural meso-clump colonies (tree/bamboo
    //    drip rings, stream banks, fertile swales & patchy riparian pockets — never an unbroken
    //    parallel ribbon along the riverbank that forms a tonal step against mid meadow).
    float tallWeight = 0.0f;
    const float vergeBuffer = drip ? 1.0f : (Smooth(1.80f, 3.40f, verge) * Smooth(1.60f, 3.60f, yardDist));
    if (vergeBuffer > 0.05f) {
        const float riverPocket = Smooth(3.2f, 6.4f, bankDist - 1.4f * edgeWarp) *
                                  (1.0f - Smooth(15.0f, 26.0f, bankDist - 3.2f * edgeWarp)) *
                                  Smooth(0.50f, 0.76f, macroColony) *
                                  Smooth(0.36f, 0.66f, microPatch);
        tallWeight = fmaxf(tallWeight, riverPocket * 0.76f);

        if (x > -68.0f && x < -12.0f) {
            const float streamAff = (1.0f - Smooth(2.6f, 6.2f, fabsf(z - StreamZ(x)) - 1.4f * edgeWarp)) *
                                    Smooth(0.24f, 0.52f, microPatch);
            tallWeight = fmaxf(tallWeight, streamAff * 0.82f);
        }

        const float canopy = VillageCanopyInfluence(x, z);
        const float shelterAff = drip ? 0.82f : Smooth(0.26f, 0.58f, canopy - 0.10f * edgeWarp) * 0.80f;
        tallWeight = fmaxf(tallWeight, shelterAff);

        const float swaleMetric = moisture + 0.34f * macroColony + 0.22f * microPatch;
        tallWeight = fmaxf(tallWeight, Smooth(0.84f, 1.04f, swaleMetric) * 0.72f);
        tallWeight *= vergeBuffer;
    }

    // Smooth dithered selection: pure cores stay homogeneous, borders feather naturally via Medium tufts
    if (shortWeight > tallWeight) {
        if (dice < shortWeight) return MAP_GRASS_TIER_SHORT;
        return MAP_GRASS_TIER_MEDIUM;
    }
    if (tallWeight > 0.08f && dice < tallWeight)
        return MAP_GRASS_TIER_TALL;
    return MAP_GRASS_TIER_MEDIUM;
}

static MapGrassTier VillageShortTierOnly(float x, float z, float moisture, float edgeFactor, void *userData)
{
    (void)x; (void)z; (void)moisture; (void)edgeFactor; (void)userData;
    return MAP_GRASS_TIER_SHORT;
}

static void FillBaiDauGrassTiers(MapGrassTierSpec tiers[3])
{
    // Tier 1: Cỏ lùn thấp — wide spreading sage-moss creeping turf hugging bare margins
    tiers[0] = (MapGrassTierSpec){
        .minBladeHeight = 0.08f,
        .maxBladeHeight = 0.21f,
        .minBladeWidth = 0.0145f,
        .maxBladeWidth = 0.0205f,
        .clumpHeightVariation = 0.72f,
        .collarScale = 1.50f,
        .leanScale = 1.55f,
        .droopScale = 0.72f,
        .flowBiasScale = 0.30f,
        .seedheadChance = -1.0f,
        .rootTint = {52, 70, 38, 255},
        .tipTint = {114, 138, 62, 255},
    };
    // Tier 2: Cỏ tầm trung — sunlit mature Vietnamese village meadow (#526E32 -> #829E45)
    tiers[1] = (MapGrassTierSpec){
        .minBladeHeight = 0.24f,
        .maxBladeHeight = 0.48f,
        .minBladeWidth = 0.0155f,
        .maxBladeWidth = 0.0225f,
        .clumpHeightVariation = 0.88f,
        .collarScale = 1.12f,
        .leanScale = 1.04f,
        .droopScale = 1.02f,
        .flowBiasScale = 0.34f,
        .seedheadChance = 0.04f,
        .rootTint = {48, 66, 35, 255},
        .tipTint = {120, 144, 64, 255},
    };
    // Tier 3: Cỏ tầm cao — localized wild/riparian tussocks with warm sunlit olive crests
    tiers[2] = (MapGrassTierSpec){
        .minBladeHeight = 0.48f,
        .maxBladeHeight = 0.88f,
        .minBladeWidth = 0.0175f,
        .maxBladeWidth = 0.0260f,
        .clumpHeightVariation = 0.96f,
        .collarScale = 0.88f,
        .leanScale = 1.06f,
        .droopScale = 1.24f,
        .flowBiasScale = 0.36f,
        .seedheadChance = 0.12f,
        .rootTint = {46, 64, 34, 255},
        .tipTint = {134, 150, 72, 255},
    };
}

static bool VillageFlowerExcluded(float x, float z, void *ctx)
{
    (void)ctx;
    return InYard(x, z, -60.0f, -26.0f, 5.0f, 4.0f) || VillageStreamMask(x, z) > 0.18f ||
           !VillageFoliageClear(x, z, 0.42f);
}

static void CreateVillageFlora(void)
{
    // Seven blades per tuft stay below the 256 x 8192 canonical atlas limit (299,593 max).
    enum { GRASS_LIMIT = 295000, REED_LIMIT = 740, SHRUB_LIMIT = 128 };
    MapMeadowPlacement *grass = MemAlloc(GRASS_LIMIT * sizeof(*grass));
    MapMeadowPlacement *reeds = MemAlloc(REED_LIMIT * sizeof(*reeds));
    MapShrubPlacement *shrubs = MemAlloc(SHRUB_LIMIT * sizeof(*shrubs));
    const float density = LamKinhDensityScale();
    if (density > 1.15f)
        TraceLog(LOG_WARNING, "LAM_KINH_FLORA: density=%.2f exceeds atlas headroom; village tufts stay capped at %d (reservoir thinning increases)", density, GRASS_LIMIT);
    MapFloraMeadowConfig meadow = {
        .minBounds = {-94.0f, -93.0f}, .maxBounds = {71.6f, 100.2f},
        .spacing = 0.232f / sqrtf(density),
        .densityFn = VillageGrassCover,
        .edgeTaperFn = VillageGrassEdgeTaper,
        .moistureFn = VillageGrassMoisture,
        .grassTierFn = VillageGrassTier,
        .heightScaleFn = VillageGrassHeightScale,
        .sampleGround = SampleFertileGround,
    };
    int grassCount = MapFlora_GenerateMeadowPlacements(grass, GRASS_LIMIT, NULL, (Vector3){0}, meadow);
    // Fringing grass along all E-W and N-S rice paddy earthen dikes (bờ ruộng)
    if (grass) {
        const float dikeTopY = YARD_Y + 0.08f;
        float ewRidges[16], nsRidges[16];
        const int ewRidgeCount = MapPaddyLayout_FillEwRidges(&kRiceLayout, ewRidges, 16);
        const int nsRidgeCount = MapPaddyLayout_FillNsRidges(&kRiceLayout, nsRidges, 16);
        for (int field = 0; field < ewRidgeCount && grassCount < GRASS_LIMIT; ++field) {
            const float zBase = ewRidges[field];
            for (int s = 0; s < 120 && grassCount < GRASS_LIMIT; ++s) {
                const uint32_t seed = 91003u + (uint32_t)(field * 997 + s * 31);
                const float x = (kRiceLayout.minX - 0.2f) + ((kRiceLayout.maxX - kRiceLayout.minX) + 0.5f) * ((float)s / 119.0f) + 0.26f * (UnitHash(seed) - 0.5f);
                const float zCenter = zBase + 0.10f * sinf(x * 0.42f + field);
                if (VillageRoadClearance(x, zCenter) < 0.42f) continue;
                const bool nearRoad = VillageRoadClearance(x, zCenter) < 1.65f;
                if (nearRoad && UnitHash(seed + 199u) < 0.55f) continue;
                for (int side = -1; side <= 1 && grassCount < GRASS_LIMIT; side += 2) {
                    const float z = zCenter + (float)side * (0.24f + 0.30f * UnitHash(seed + (uint32_t)(side + 3) * 19u));
                    const float roll = UnitHash(seed + (uint32_t)(side + 5) * 43u);
                    const MapGrassTier dikeTier = nearRoad ? MAP_GRASS_TIER_SHORT
                                                           : (roll > 0.86f ? MAP_GRASS_TIER_TALL : MAP_GRASS_TIER_MEDIUM);
                    const float h = (dikeTier == MAP_GRASS_TIER_SHORT)  ? (0.12f + 0.09f * roll)
                                  : (dikeTier == MAP_GRASS_TIER_TALL)   ? (0.60f + 0.24f * roll)
                                                                        : (0.28f + 0.18f * roll);
                    const float r = (dikeTier == MAP_GRASS_TIER_SHORT ? 0.22f : 0.19f) + 0.10f * UnitHash(seed + (uint32_t)(side + 7) * 71u);
                    grass[grassCount++] = VillageTieredTuft((Vector3){x, dikeTopY, z}, h, r, seed + (uint32_t)(side + 2), dikeTier);
                }
            }
        }
        for (int col = 0; col < nsRidgeCount && grassCount < GRASS_LIMIT; ++col) {
            for (int s = 0; s < 180 && grassCount < GRASS_LIMIT; ++s) {
                const uint32_t seed = 98017u + (uint32_t)(col * 1511 + s * 37);
                const float z = kRiceLayout.minZ + (kRiceLayout.maxZ - kRiceLayout.minZ) * ((float)s / 179.0f) + 0.26f * (UnitHash(seed) - 0.5f);
                const float xCenter = nsRidges[col] + 0.09f * sinf(z * 0.36f + col * 2.1f);
                if (VillageRoadClearance(xCenter, z) < 0.42f) continue;
                const bool nearRoad = VillageRoadClearance(xCenter, z) < 1.75f;
                if (nearRoad && UnitHash(seed + 211u) < 0.55f) continue;
                for (int side = -1; side <= 1 && grassCount < GRASS_LIMIT; side += 2) {
                    const float x = xCenter + (float)side * (0.24f + 0.30f * UnitHash(seed + (uint32_t)(side + 3) * 23u));
                    const float roll = UnitHash(seed + (uint32_t)(side + 5) * 53u);
                    const MapGrassTier dikeTier = nearRoad ? MAP_GRASS_TIER_SHORT
                                                           : (roll > 0.86f ? MAP_GRASS_TIER_TALL : MAP_GRASS_TIER_MEDIUM);
                    const float h = (dikeTier == MAP_GRASS_TIER_SHORT)  ? (0.12f + 0.09f * roll)
                                  : (dikeTier == MAP_GRASS_TIER_TALL)   ? (0.60f + 0.24f * roll)
                                                                        : (0.28f + 0.18f * roll);
                    const float r = (dikeTier == MAP_GRASS_TIER_SHORT ? 0.22f : 0.19f) + 0.10f * UnitHash(seed + (uint32_t)(side + 7) * 79u);
                    grass[grassCount++] = VillageTieredTuft((Vector3){x, dikeTopY, z}, h, r, seed + (uint32_t)(side + 2), dikeTier);
                }
            }
        }
        // Organic short creeping shoulder grass along the dry approach berm between the cart road and rice paddies.
        for (int s = 0; s < 110 && grassCount < GRASS_LIMIT; ++s) {
            const uint32_t seed = 104729u + (uint32_t)(s * 53);
            const float x = Lerp(kRiceLayout.minX - 0.8f, kRiceLayout.maxX + 0.8f, (float)s / 109.0f)
                          + 0.35f * (UnitHash(seed + 7u) - 0.5f);
            const RoadStation st = RoadAt(x);
            for (int side = -1; side <= 1 && grassCount < GRASS_LIMIT; side += 2) {
                if (UnitHash(seed + (uint32_t)(side + 4) * 31u) < 0.36f) continue;
                const float z = st.z + (float)side * (st.halfWidth + 0.12f + 0.58f * UnitHash(seed + (uint32_t)(side + 5) * 19u));
                if (VillageRoadClearance(x, z) < 0.15f) continue;
                const float h = 0.11f + 0.10f * UnitHash(seed + (uint32_t)(side + 6) * 41u);
                const float r = 0.21f + 0.12f * UnitHash(seed + (uint32_t)(side + 8) * 67u);
                grass[grassCount++] = VillageTieredTuft((Vector3){x, GetGroundHeightLamKinhMap(x, z), z}, h, r, seed + (uint32_t)(side + 3), MAP_GRASS_TIER_SHORT);
            }
        }
    }
    // Append low creeping groundcover turf (Tier 1: Short) beneath open meadow and tall-grass canopies
    // so vertical layering hugs the soil without altering dike root IDs.
    const char *mode = getenv("WUXING_BAI_DAU_MEADOW");
    const bool baseline = mode && strcmp(mode, "baseline") == 0;
    const bool fullCurves = mode && strcmp(mode, "full") == 0;
    if (grass && !baseline && grassCount < GRASS_LIMIT) {
        meadow.seed = 0xbad517u;
        meadow.spacing = 0.398f / sqrtf(density);
        meadow.densityFn = VillageUnderstoreyCover;
        meadow.grassTierFn = VillageShortTierOnly;
        grassCount += MapFlora_GenerateMeadowPlacements(grass + grassCount, GRASS_LIMIT - grassCount,
                                                        NULL, (Vector3){0}, meadow);
    }
    int reedCount = 0;
    int shrubCount = 0;

    // 3-level Macro -> Meso -> Micro reed (Cỏ Lau) cluster generator:
    //   Macro (10-40m): moist riverbank coves & village stream bends with open meadow sightlines
    //   Meso  (1.0-3.2m): discrete reed tussock colonies with distinct height & density profiles
    //   Micro (0.15-1.6m): tall mature culms at cluster core, shorter arching shoots at fringe,
    //                      outward radial fountain yaw so plumes fan organically (no synchronized clones)
    if (reeds) {
        // 1. Riverbank reed colonies (Macro coves -> Meso clusters -> Micro stems)
        for (int c = 0; c < 64 && reedCount < REED_LIMIT - 120; ++c) {
            const uint32_t cSeed = 69007u + (uint32_t)c * 977u;
            const float zCenter = -92.0f + 172.0f * ((float)c / 63.0f) + (UnitHash(cSeed + 11u) - 0.5f) * 3.6f;
            // Macro cove mask (aperiodic low-frequency) + keep clear of the Southwest river landing (z ~ 25..34)
            const float macroCove = 0.5f + 0.5f * (0.58f * sinf(zCenter * 0.085f + 0.7f) +
                                                   0.42f * cosf(zCenter * 0.145f - 1.3f));
            const bool southFrameCove = (zCenter >= 35.5f && zCenter <= 42.0f);
            if (macroCove < 0.36f && !southFrameCove) continue;
            if (zCenter > 24.5f && zCenter < 34.5f) continue;

            const float bankOffset = 2.65f + 5.8f * powf(UnitHash(cSeed + 23u), 0.85f);
            const float xCenter = RiverBank(zCenter) + bankOffset;
            if (NearBankEvent(xCenter, zCenter) || !VillageFoliageClear(xCenter, zCenter, 0.35f)) continue;

            const float clusterRadius = 0.70f + 1.35f * UnitHash(cSeed + 37u);
            const float clusterStature = 0.78f + 0.44f * UnitHash(cSeed + 53u);
            const float clusterYawBase = UnitHash(cSeed + 71u) * 360.0f;
            const int stems = 7 + (int)(UnitHash(cSeed + 89u) * 9.0f);

            for (int s = 0; s < stems && reedCount < REED_LIMIT - 120; ++s) {
                const uint32_t sSeed = cSeed ^ ((uint32_t)(s + 1) * 2654435761u);
                const float rFrac = powf(UnitHash(sSeed + 13u), 0.68f); // Denser core, feathered fringe
                const float ang = UnitHash(sSeed + 29u) * 6.2831853f;
                const float dx = cosf(ang) * (clusterRadius * rFrac);
                const float dz = sinf(ang) * (clusterRadius * rFrac);
                const float x = xCenter + dx;
                const float z = zCenter + dz;
                if (x < RiverBank(z) + 1.85f || NearBankEvent(x, z) || !VillageFoliageClear(x, z, 0.19f)) continue;
                Vector3 ground;
                if (!SampleFertileGround(x, z, &ground)) continue;

                // Tall mature culms near cluster core (1.35-1.92m), shorter young shoots at perimeter (0.82-1.25m)
                const float coreBoost = 1.0f - 0.38f * rFrac;
                const float h = Clamp((1.22f + 0.56f * UnitHash(sSeed + 57u)) * clusterStature * coreBoost, 0.80f, 1.96f);
                const float rad = (0.18f + 0.16f * UnitHash(sSeed + 423u)) * (0.80f + 0.30f * coreBoost);
                // Outward fountain yaw from cluster center mixed with organic randomness
                const float radialDeg = atan2f(dz, dx) * RAD2DEG;
                const float yawDeg = (rFrac > 0.22f)
                    ? (radialDeg + (UnitHash(sSeed + 101u) - 0.5f) * 95.0f)
                    : (clusterYawBase + UnitHash(sSeed + 101u) * 360.0f);
                MapMeadowPlacement mp = VillageTuft(ground, h, rad, sSeed);
                mp.rotationDeg = yawDeg;
                reeds[reedCount++] = mp;
            }
        }
        // 2. Village stream reed clusters
        for (int c = 0; c < 14 && reedCount < REED_LIMIT; ++c) {
            const uint32_t cSeed = 79117u + (uint32_t)c * 613u;
            const float xCenter = -59.0f + 36.0f * ((float)c / 13.0f) + (UnitHash(cSeed + 7u) - 0.5f) * 2.4f;
            const float side = (c % 2 == 0) ? 1.0f : -1.0f;
            const float zCenter = StreamZ(xCenter) + side * (1.45f + 1.65f * UnitHash(cSeed + 19u));
            const float clusterRadius = 0.65f + 0.95f * UnitHash(cSeed + 31u);
            const float clusterStature = 0.80f + 0.38f * UnitHash(cSeed + 47u);
            const int stems = 6 + (int)(UnitHash(cSeed + 67u) * 6.0f);
            for (int s = 0; s < stems && reedCount < REED_LIMIT; ++s) {
                const uint32_t sSeed = cSeed ^ ((uint32_t)(s + 1) * 2246822519u);
                const float rFrac = powf(UnitHash(sSeed + 17u), 0.68f);
                const float ang = UnitHash(sSeed + 41u) * 6.2831853f;
                const float dx = cosf(ang) * (clusterRadius * rFrac);
                const float dz = sinf(ang) * (clusterRadius * rFrac);
                const float x = xCenter + dx;
                const float z = zCenter + dz;
                if (!VillageFoliageClear(x, z, 0.19f)) continue;
                Vector3 ground;
                if (!SampleFertileGround(x, z, &ground)) continue;
                const float coreBoost = 1.0f - 0.36f * rFrac;
                const float h = Clamp((1.16f + 0.54f * UnitHash(sSeed + 59u)) * clusterStature * coreBoost, 0.80f, 1.88f);
                const float rad = (0.18f + 0.15f * UnitHash(sSeed + 83u)) * (0.80f + 0.30f * coreBoost);
                MapMeadowPlacement mp = VillageTuft(ground, h, rad, sSeed);
                mp.rotationDeg = atan2f(dz, dx) * RAD2DEG + (UnitHash(sSeed + 109u) - 0.5f) * 95.0f;
                reeds[reedCount++] = mp;
            }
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

    MapFloraStyle floraStyle = {
        .wildflowers = {
            .seed = 0x7541u,
            .species = {MAP_FLOWER_SPECIES_TUYET_LIEN, MAP_FLOWER_SPECIES_KIM_CUC,
                        MAP_FLOWER_SPECIES_U_LAN, MAP_FLOWER_SPECIES_HUAN_Y},
            .exclude = VillageFlowerExcluded,
        },
        .grassRootColor = {48, 66, 35, 255},
        .grassTipColor = {120, 144, 64, 255},
        .bladesPerClump = 7,
        .bladeSegments = 4,
        .bladeWidthScale = 0.165f,
        .grassGrowthForm = MAP_MEADOW_GROWTH_GRASS,
        .fullCurveDistance = (baseline || fullCurves) ? 0.0f : 18.0f,
        .packedAtlas = true,
        .noFocalLod = true,
        .useGrassTiers = true,
        .lodDistance = 32.0f,
        .midLodDistance = 19.5f,
        .drawDistance = 76.0f,
        .shadowDistance = 22.0f,
        .reedRootColor = {22, 42, 18, 255},
        .reedTipColor = {104, 132, 60, 255},
        .botanicalVariation = 0.68f,
        .enableCoLauPlumes = true,
        .coLauOnReeds = true,
        .coLauPlumeDensity = 0.68f,
        .coLauPlumeTint = {240, 234, 210, 255},
        .shrubPlacements = shrubs,
        .shrubCount = shrubCount,
        .shrubDrawDistance = 89.0f,
        .minBladeHeight = 0.25f,
        .maxBladeHeight = 0.66f,
        .minBladeWidth = 0.0145f,
        .maxBladeWidth = 0.0205f,
        .clumpHeightVariation = 1.08f,
    };
    FillBaiDauGrassTiers(floraStyle.grassTiers);
    s_flora = MapProp_CreateFloraSystem(grass, grassCount, reeds, reedCount, NULL, NULL, 0, floraStyle);
    int shortCount = 0, midCount = 0, tallCount = 0;
    for (int i = 0; i < grassCount; ++i) {
        if (grass[i].tier == MAP_GRASS_TIER_SHORT) shortCount++;
        else if (grass[i].tier == MAP_GRASS_TIER_TALL) tallCount++;
        else midCount++;
    }
    s_terrainGrain = CreateTerrainGrain(grass, s_flora.valleyGrassCount);
    MemFree(grass);
    MemFree(reeds);
    MemFree(shrubs);
    TraceLog(LOG_INFO, "LAM_KINH_FLORA: grass=%d (short=%d mid=%d tall=%d) reeds=%d shrubs=%d",
             s_flora.valleyGrassCount, shortCount, midCount, tallCount, s_flora.reedCount, s_flora.shrubCount);
}

enum { RICE_ROWS = 28, RICE_COLUMNS = 68, RICE_FIELDS = 6 }; // capacity estimate; the layout derives the real grid

static float RiceGroundY(float x, float z, void *ctx)
{
    (void)ctx;
    return Grounded(x, z).y;
}

static float RiceRoadClearance(float x, float z, void *ctx)
{
    (void)ctx;
    return VillageRoadClearance(x, z);
}

// The approach crosses one parcel and grazes its neighbour; the toolkit
// generator fits each column's row interval against the road clearance by
// bisection (the bespoke RiceRowBoundary logic, generalized to the layout).
static int PlaceRice(MapMeadowPlacement *rice)
{
    return MapPaddyLayout_GenerateRice(&kRiceLayout, rice, RICE_ROWS * RICE_COLUMNS * RICE_FIELDS,
                                       RiceGroundY, NULL, RiceRoadClearance, NULL);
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
        .chunkSize = 24.0f,
        .noFocalLod = true,
        .lodDistance = 25.0f,
        .midLodDistance = 13.0f,
        .drawDistance = 175.0f,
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
        const MapRockArchetype type = i < (count - 6) ? MAP_ROCK_LIMESTONE : MAP_ROCK_RIVER_STONE;
        Vector3 position = Grounded(marker.x, marker.z);
        MapProp_AddGroundedRock(&s_villageRocks, position, size, size * 0.66f, 83.0f * i, type, LamKinhTerrainHeightCb, NULL);
    }
}

// The village supplies its own grid sampler and depositional zones. The
// toolkit fits and shades each piece exactly as it does on DEM landscapes.
static bool VillageDebrisSurface(float x, float z, Vector3 *point, Vector3 *normal)
{
    if (!SampleGroundSurfaceLamKinhMap(x,z,point,normal) || point->y <= WATER_Y + 0.04f)
        return false;
    // Match s_approachModel liftY (0.065m) on the village-gate cart road ribbon.
    if (x >= 95.0f && x <= 155.0f) {
        const RoadStation st = RoadAt(x);
        if (fabsf(z - st.z) < st.halfWidth) point->y += 0.062f;
    }
    return true;
}

static void CreateVillageDebris(void)
{
    enum { BED = 420, BANK = 480, LITTER = 1050, PATH_EXTRA = 3800 };
    const int cap = BED + BANK + LITTER + PATH_EXTRA;
    MapDebrisPlacement *items = MemAlloc((unsigned int)cap * sizeof(*items));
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
            x = -55 + 120*u;
            z = -88 + 151*v;
            if (!VillageFoliageClear(x,z,-0.69f) || NearBankEvent(x,z)) continue;
            p.type = UnitHash(seed+357) < 0.17f ? MAP_DEBRIS_TWIG : MAP_DEBRIS_LEAF;
            if (p.type == MAP_DEBRIS_LEAF && UnitHash(seed+710) < 0.27f)
                p.color = (Color){137,142,70,255};
        }
        p.position = (Vector3){x,0,z};
        items[count++] = p;
    }
    count = MapProp_AppendPathDebris(items, count, cap,
                                     kPaths, (int)(sizeof(kPaths) / sizeof(kPaths[0])),
                                     6101u, 2.6f, 1.15f);
    const int gateLegs = ROAD_TOTAL < 12 ? ROAD_TOTAL : 12;
    count = MapProp_AppendPathDebris(items, count, cap,
                                     s_road, gateLegs,
                                     6211u, 3.0f, 1.25f);
    s_groundDebris = MapProp_CreateDebrisSystemEx(items,count,(MapDebrisConfig){
        .sampleSurface = VillageDebrisSurface, .style = MAP_DEBRIS_RIVER,
        .scatterChips = true, .drawDistance = 72});
    MemFree(items);
}
