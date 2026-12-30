// Roadside thickets share the regional tree renderer. The smaller plants use
// one instance set with near/far culling across all nine stretches.
static MapShrubSystem s_roadShrubs;
static MapRockSystem s_roadRocks;

static bool RoadPlantSite(float x, float z, float clearance, Vector3 *ground)
{
    if (OnApproach(x,z,clearance) || MapWorldStream_IsFoliageExcluded(&s_worldStream,x,z)) return false;
    Vector3 normal;
    return SampleLamKinhTerrain(x,z,ground,&normal) && normal.y > 0.73f &&
           ground->y > REGIONAL_WATER_Y + 0.35f && !GetWaterInfoLamKinhMap(x,z,NULL,NULL);
}

static bool RoadRockSite(float x, float z, float radius, void *ctx)
{
    (void)ctx;
    Vector3 ground;
    return RoadPlantSite(x,z,4.2f+1.35f*radius,&ground);
}

static void RoadTree(MapTreePlacement *trees, int *count, float x, float z,
                     MapTreeArchetype type, float scale, uint32_t seed)
{
    Vector3 p;
    if (*count >= REGION_TREE_LIMIT || !RoadPlantSite(x,z,5.9f,&p)) return;
    const float aspect = 0.88f + 0.35f*UnitHash(seed+2u);
    trees[(*count)++] = (MapTreePlacement){
        .position = p, .scaleXZ = scale, .scaleY = scale*aspect,
        .rotationDeg = 360.0f*UnitHash(seed+4u), .phase = UnitHash(seed+8u),
        .canopyTint = ColorLerp((Color){161,192,128,255},(Color){225,235,170,255},UnitHash(seed)),
        .archetype = type,
    };
}

static void PlantRoadWoods(MapTreePlacement *trees, int *count)
{
    // Offset cells on both sides, leaving sight lines toward the water,
    // field entrances and the arch. Denser woods climb the northern slopes.
    for (int col = 0; col < 326; ++col) {
        const float x0 = 155.0f + col*8.0f;
        const RoadStation road = RoadAt(x0);
        for (int row = -12; row <= 8; ++row) {
            if (row == 0) continue;
            const uint32_t seed = (uint32_t)(302017 + 971*col + 37*row);
            const float x = x0 + 5.0f*(UnitHash(seed)-0.5f);
            const float z = road.z + row*8.0f + 5.0f*(UnitHash(seed+7u)-0.5f);
            const float cover = RoadWoodland(x,z);
            if (UnitHash(seed+19u) >= cover) continue;
            const bool near = abs(row) <= 2;
            if (near && ((x > 170 && x < 195) || (x > 1135 && x < 1185) ||
                         (x > 2666 && x < 2724))) continue;
            const bool bamboo = near && ((x > 805 && x < 880) || (x > 1530 && x < 1725));
            if (bamboo) {
                for (int j = 0; j < 5; ++j) {
                    const uint32_t stalk = seed + (uint32_t)j*91u;
                    RoadTree(trees,count,x+4*UnitHash(stalk+5u)-2,z+4*UnitHash(stalk+11u)-2,
                             MAP_TREE_BAMBOO,0.86f+0.55f*UnitHash(stalk+15u),stalk);
                }
                continue;
            }
            const bool bank = row > 0 && x > 1740 && x < 2150;
            const MapTreeArchetype type = bank ? MAP_TREE_WEEPING_WILLOW :
                (x > 430 && x < 600 && row < -5 && UnitHash(seed+18u) < 0.24f) ?
                MAP_TREE_ANCIENT_PINE : MAP_TREE_VALLEY_BROADLEAF;
            RoadTree(trees,count,x,z,type,0.85f+0.54f*UnitHash(seed+17u),seed);
        }
    }
    // Fruit trees in rows opposite the farm and along the market approach.
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 13; ++col) {
            const uint32_t seed = (uint32_t)(77411 + 311*row + col*17);
            const float x = 1125.0f + 6.0f*col + 0.65f*UnitHash(seed+5u);
            const float z = 131.0f + 5.6f*row + 0.55f*UnitHash(seed+6u);
            RoadTree(trees,count,x,z,MAP_TREE_GUAVA,0.82f+0.18f*UnitHash(seed+7u),seed);
        }
    }
    for (int i = 0; i < 11; ++i) {
        RoadTree(trees,count,2655+i*11,168,MAP_TREE_VALLEY_BROADLEAF,1.18f,500u+i);
        RoadTree(trees,count,2655+i*11,192,MAP_TREE_VALLEY_BROADLEAF,1.18f,610u+i);
    }
}

static void CreateRoadVerge(void)
{
    enum { GROUPS = 490, PER_GROUP = 7, RIPARIAN_CAP = 520 };
    MapShrubPlacement *plants = MemAlloc((GROUPS * PER_GROUP + RIPARIAN_CAP) * sizeof(*plants));
    if (!plants) return;
    int count = 0;
    for (int i = 0; i < GROUPS; ++i) {
        const uint32_t seed = 140413u + (uint32_t)i*419u;
        const float x0 = 155.0f + 5.29f*i;
        const int side = UnitHash(seed) < 0.5f ? -1 : 1;
        const float setback = 1.0f + 3.8f*UnitHash(seed+9u);
        const bool blossom = UnitHash(seed+72u) < 0.25f;
        for (int j = 0; j < PER_GROUP; ++j) {
            const uint32_t plant = seed + (uint32_t)j*41u;
            const float x = x0 + 10.0f*UnitHash(plant+1u)-5.0f;
            const RoadStation road = RoadAt(x);
            const float z = road.z + side*(road.halfWidth+setback+2.8f*UnitHash(plant+2u));
            Vector3 p;
            if (!RoadPlantSite(x,z,4.15f,&p)) continue;
            const float scale = 0.46f+0.60f*UnitHash(plant+3u);
            p.y -= 0.06f;
            plants[count++] = (MapShrubPlacement){
                .position=p, .scaleXZ=scale, .scaleY=scale*(0.66f+0.5f*UnitHash(plant+4u)),
                .rotationDeg=360*UnitHash(plant+6u), .phase=UnitHash(plant+7u),
                .foliageTint=ColorLerp((Color){125,155,98,255},(Color){212,220,138,255},UnitHash(plant+8u)),
                .accentTint=blossom ? (Color){244,182,155,255} : (Color){206,214,162,255},
                .archetype=blossom ? MAP_SHRUB_MEADOW_DOG_ROSE : MAP_SHRUB_MEADOW_ELDERBERRY,
            };
        }
    }
    // Riparian reed/sedge clumps & understory hillside bushes framing Sông Chu bends and
    // midground woodland bases (natural water -> wet bank -> reeds -> shrubs -> trees gradient).
    const int capTotal = GROUPS * PER_GROUP + RIPARIAN_CAP;
    for (int i = 0; i < 180 && count < capTotal; ++i) {
        const uint32_t seed = 281731u + (uint32_t)i * 613u;
        const float x = -110.0f + 720.0f * UnitHash(seed + 1u);
        const float z = 96.0f + 265.0f * UnitHash(seed + 2u);
        if (InsideVillageTerrain(x, z)) continue;
        Vector3 p, n;
        if (!SampleLamKinhTerrain(x, z, &p, &n) || n.y < 0.70f) continue;
        const float aboveWater = p.y - REGIONAL_WATER_Y;
        const bool isBank = (aboveWater > 0.25f && aboveWater < 2.6f && RegionalRiverDistance(x, z) < 138.0f);
        const bool isUnderstory = (aboveWater >= 2.6f && aboveWater < 14.0f &&
                                   sinf(x * 0.022f + z * 0.018f) * cosf(x * 0.014f - z * 0.025f) > 0.22f);
        if (!isBank && !isUnderstory) continue;
        if (GetWaterInfoLamKinhMap(x, z, NULL, NULL) || OnApproach(x, z, 4.5f)) continue;
        const int clusterN = isBank ? (2 + (int)(UnitHash(seed + 3u) * 3.0f)) : (1 + (int)(UnitHash(seed + 3u) * 2.0f));
        for (int k = 0; k < clusterN && count < capTotal; ++k) {
            const uint32_t ks = seed + (uint32_t)k * 97u;
            const float sx = x + (UnitHash(ks + 5u) - 0.5f) * 6.5f;
            const float sz = z + (UnitHash(ks + 7u) - 0.5f) * 6.5f;
            Vector3 sp, sn;
            if (!SampleLamKinhTerrain(sx, sz, &sp, &sn) || sn.y < 0.68f) continue;
            if (sp.y < REGIONAL_WATER_Y + 0.20f || GetWaterInfoLamKinhMap(sx, sz, NULL, NULL)) continue;
            const float sc = isBank ? (0.65f + 0.58f * UnitHash(ks + 11u)) : (0.55f + 0.55f * UnitHash(ks + 11u));
            sp.y -= 0.08f;
            const bool reedClump = isBank && (UnitHash(ks + 13u) < 0.68f);
            plants[count++] = (MapShrubPlacement){
                .position = sp,
                .scaleXZ = sc * (reedClump ? 0.92f : 1.15f),
                .scaleY = sc * (reedClump ? (1.05f + 0.45f * UnitHash(ks + 17u)) : (0.68f + 0.36f * UnitHash(ks + 17u))),
                .rotationDeg = 360.0f * UnitHash(ks + 19u),
                .phase = UnitHash(ks + 23u),
                .foliageTint = reedClump
                    ? ColorLerp((Color){118, 146, 86, 255}, (Color){176, 184, 108, 255}, UnitHash(ks + 29u))
                    : ColorLerp((Color){106, 138, 82, 255}, (Color){166, 182, 106, 255}, UnitHash(ks + 29u)),
                .accentTint = (Color){196, 204, 146, 255},
                .archetype = reedClump ? MAP_SHRUB_ARID_AGAVE : MAP_SHRUB_MEADOW_ELDERBERRY,
            };
        }
    }
    s_roadShrubs = MapProp_CreateShrubSystem(plants, count, NULL, (Vector3){0}, 145.0f);
    MemFree(plants);

    s_roadRocks = MapProp_CreateRockSystem("assets/textures/rocks/limestone_diffuse.png",
        "assets/textures/rocks/limestone_normal.png","assets/textures/rocks/limestone_roughness.png",480);
    for (int i = 0; i < 96; ++i) {
        const uint32_t seed = 5309u + (uint32_t)i*157u;
        const bool hill = i < 48;
        const float x0 = hill ? 374.0f + 5.55f*i : 1780.0f + 7.2f*(i-48);
        const float z0 = RoadAt(x0).z + (hill ? -1 : 1)*(8.3f + 12.0f*UnitHash(seed));
        if (x0 > 1924 && x0 < 1965) continue;
        float r = (hill ? 2.38f : 1.15f)*(0.80f+0.42f*UnitHash(seed+5u));
        float height = r*(hill ? 0.70f+0.44f*UnitHash(seed+6u) : 0.57f);
        MapRockItem anchor = {{x0,0,z0},r,height,360*UnitHash(seed+9u),
                              hill ? MAP_ROCK_LIMESTONE : MAP_ROCK_RIVER_STONE};
        MapProp_AddGroundedRockCluster(&s_roadRocks,anchor,5,1.95f*r,seed,
                                       LamKinhTerrainHeightCb,RoadRockSite,NULL);
    }
    TraceLog(LOG_INFO,"LAM_KINH_VERGE: shrubs=%d rocks=%d",count,s_roadRocks.count);
}
