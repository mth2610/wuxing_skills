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
    enum { GROUPS = 490, PER_GROUP = 7 };
    MapShrubPlacement *plants = MemAlloc(GROUPS*PER_GROUP*sizeof(*plants));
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
    s_roadShrubs = MapProp_CreateShrubSystem(plants,count,NULL,(Vector3){0},105.0f);
    MemFree(plants);

    s_roadRocks = MapProp_CreateRockSystem("assets/textures/rocks/limestone_diffuse.png",
        "assets/textures/rocks/limestone_normal.png","assets/textures/rocks/limestone_roughness.png",480);
    for (int i = 0; i < 96; ++i) {
        const uint32_t seed = 5309u + (uint32_t)i*157u;
        const bool hill = i < 48;
        const float x0 = hill ? 374.0f + 5.55f*i : 1780.0f + 7.2f*(i-48);
        const float z0 = RoadAt(x0).z + (hill ? -1 : 1)*(8.3f + 12.0f*UnitHash(seed));
        if (x0 > 1924 && x0 < 1965) continue;
        for (int j = 0; j < 5; ++j) {
            const uint32_t stone = seed + (uint32_t)j*31u;
            const float x = x0 + 6.0f*UnitHash(stone+3u)-3.0f;
            const float z = z0 + 4.8f*UnitHash(stone+4u)-2.4f;
            const float r = (hill ? 1.7f : 0.82f)*(0.48f+UnitHash(stone+5u))*(j == 0 ? 1.55f : 0.72f);
            Vector3 p;
            if (!RoadPlantSite(x,z,4.2f+1.35f*r,&p)) continue;
            p.y -= r*0.29f;
            MapProp_AddRockItem(&s_roadRocks,p,r,r*(hill ? 1.22f : 0.57f),360*UnitHash(stone+9u),
                                hill ? MAP_ROCK_LIMESTONE : MAP_ROCK_RIVER_STONE);
        }
    }
    TraceLog(LOG_INFO,"LAM_KINH_VERGE: shrubs=%d rocks=%d",count,s_roadRocks.count);
}
