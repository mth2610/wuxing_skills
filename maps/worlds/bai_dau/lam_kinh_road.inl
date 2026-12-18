// The country road runs east until the Cầu Gỗ turn. A single profile drives
// the cut and fill, the visible ribbon, verge planting and lane clearance.
typedef struct { float x, z, y, halfWidth; } RoadStation;
static const RoadStation kRoad[] = {
    {90,60,0.42f,3.1f}, {150,60,1.25f,3.1f}, {191,60,2.7f,3.0f},
    {251,46,2.2f,2.85f}, {309,50,1.0f,2.9f}, {356,64,1.7f,2.8f},
    {404,112,1.2f,2.8f}, {455,164,1.6f,2.8f}, {480,176,2.1f,2.7f},
    {531,180,6.0f,2.7f}, {572,189,5.0f,2.65f}, {627,184,0.25f,2.85f},
    {660,180,-0.7f,3.0f}, {695,180,0.15f,3.3f}, {745,180,0.15f,3.3f},
    {780,180,-1.5f,3.0f}, {825,192,-1.6f,2.9f}, {879,180,-1.8f,2.7f},
    {935,174,-2.3f,2.7f}, {979,145,-2.7f,2.85f}, {1035,118,-1.1f,2.9f},
    {1091,111,0.2f,3.1f}, {1140,120,0.6f,3.15f}, {1180,120,0.6f,3.15f},
    {1223,127,0.8f,3.0f}, {1260,120,0.35f,3.1f}, {1300,120,0.12f,3.3f},
    {1340,120,0.12f,3.3f}, {1380,120,-0.2f,3.1f}, {1446,104,-0.5f,3.0f},
    {1500,113,0.1f,3.0f}, {1560,96,0.55f,2.8f}, {1610,82,-1.0f,2.7f},
    {1666,96,-1.4f,2.7f}, {1716,106,-2.2f,2.8f}, {1770,90,-2.5f,2.9f},
    {1818,76,-3.9f,2.95f}, {1860,80,-5.1f,2.85f}, {1910,90,-2.85f,3.0f},
    {1960,90,-2.85f,3.1f}, {2010,75,-1.9f,2.8f}, {2078,78,0.2f,2.9f},
    {2130,90,2.85f,3.0f}, {2180,110,5.2f,3.0f}, {2230,127,4.0f,3.1f},
    {2270,134,2.4f,3.1f}, {2328,120,1.55f,3.2f}, {2370,120,1.55f,3.2f},
    {2405,131,1.65f,3.1f}, {2430,150,3.6f,3.1f}, {2462,176,8.2f,3.2f},
    {2484,180,11.55f,3.6f}, {2525,180,11.55f,3.6f}, {2580,180,10.5f,3.2f},
    {2627,192,11.35f,3.15f}, {2670,180,11.8f,3.4f}, {2720,180,11.8f,3.4f},
    {2760,180,12.0f,3.4f}, {2790,180,12.5f,3.6f}
};

// Monotone cubic tangents keep level farm courts flat and prevent overshoot
// on the switch in grade above the river.
static float RoadCurve(float a, float b, float c, float d, float t)
{
    const float delta = c - b;
    const float m = (b-a)*delta > 0 ? 2.0f*(b-a)*delta/(c-a) : 0.0f;
    const float n = (d-c)*delta > 0 ? 2.0f*(d-c)*delta/(d-b) : 0.0f;
    return b + t*(m + t*(3.0f*delta - 2.0f*m - n + t*(m + n - 2.0f*delta)));
}

static RoadStation RoadAt(float x)
{
    const int last = (int)(sizeof(kRoad)/sizeof(kRoad[0])) - 1;
    int lo = 0, hi = last;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (x >= kRoad[mid].x) lo = mid;
        else hi = mid;
    }
    const RoadStation a = kRoad[lo > 0 ? lo-1 : lo], b = kRoad[lo];
    const RoadStation c = kRoad[hi], d = kRoad[hi < last ? hi+1 : hi];
    const float t = Clamp((x-b.x)/(c.x-b.x), 0.0f, 1.0f);
    return (RoadStation){x, RoadCurve(a.z,b.z,c.z,d.z,t), RoadCurve(a.y,b.y,c.y,d.y,t),
                         b.halfWidth + t*(c.halfWidth - b.halfWidth)};
}

static float RoadGrade(float x, float z, float dem)
{
    if (x <= 150 || x >= 2760 || z < 10 || z > 230) return dem;
    const RoadStation at = RoadAt(x);
    const float lateral = fabsf(at.z-z);
    if (lateral >= 24.0f) return dem;
    const float weight = (1.0f-Smooth(7.5f,24.0f,lateral)) *
                         Smooth(150,175,x) * (1.0f-Smooth(2730,2760,x));
    const float crown = 0.055f * (1.0f-Smooth(0.0f,at.halfWidth,lateral));
    return dem + (at.y + crown - dem)*weight;
}

enum { ROAD_START = 90, ROAD_END = 2790, ROAD_STEP = 5,
       ROAD_LEGS = (ROAD_END - ROAD_START) / ROAD_STEP,
       ROAD_TOTAL = ROAD_LEGS + sizeof(kApproach)/sizeof(kApproach[0]) };
static Path s_road[ROAD_TOTAL];

static void BuildRoadPath(void)
{
    RoadStation a = RoadAt(ROAD_START);
    for (int i = 0; i < ROAD_LEGS; ++i) {
        const RoadStation b = RoadAt(ROAD_START + (i+1)*ROAD_STEP);
        s_road[i] = (Path){{a.x,a.z}, {b.x,b.z}, 0.5f*(a.halfWidth+b.halfWidth)};
        a = b;
    }
    memcpy(s_road+ROAD_LEGS, kApproach, sizeof(kApproach));
}

static float RoadWoodland(float x, float z)
{
    if (x < 150 || x > 2760 || z < -60 || z > 270) return 0;
    const float dz = z - RoadAt(x).z;
    if (dz > 0 && ((x < 380) || (x > 1770 && x < 2130))) return 0.065f;
    if (dz > 0 && x > 1115 && x < 1210) return 0;
    const float thicket = 0.46f + 0.25f*sinf(x*0.053f + z*0.097f) + 0.19f*cosf(z*0.13f-x*0.036f);
    const float density = (x > 425 && x < 630 && dz < 0) || (x > 1515 && x < 1730) ? 0.82f :
                          (x > 1030 && x < 1270) ? 0.20f : 0.48f;
    return density*(0.32f + thicket)*(1.0f-Smooth(46,102,fabsf(dz)));
}
