// Included by map_village_kit.c. All points are in metres, with local +Z facing out.
// Cổ Loa I proportions and iconography follow the VNU catalogue in maps/docs/API.md.
// The cradle, roof construction and carved fascias are interpretations.
typedef struct {
    Vector3 origin;
    float c, s;
} DsFrame;

static Vector3 DsPoint(DsFrame f, float x, float y, float z)
{
    return VkLocalToWorld(f.origin, f.c, f.s, (Vector3){x, y, z});
}

static Texture2D DsAtlas(void)
{
    static Texture2D atlas;
    if (s_ctx.shadowPass) return (Texture2D){0};
    if (!atlas.id) atlas = VkLoadTexturePath("assets/textures/village/dong_son.png");
    return atlas;
}

static void DsPanel(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                    float u0, float u1, float v0, float v1, Color tint)
{
    VillageBake_EmitQuad(tex, false, a, (Vector2){u0,v0}, tint, b, (Vector2){u1,v0}, tint,
                         c, (Vector2){u1,v1}, tint, d, (Vector2){u0,v1}, tint);
}

// The face tilts towards the viewer. Use the same rigid basis for shell, handles and feet.
static Vector3 DsDrumPoint(DsFrame f, float angle, float r, float h)
{
    const float z = r*sinf(angle);
    const float c = cosf(24.0f*DEG2RAD), s = sinf(24.0f*DEG2RAD);
    return DsPoint(f, r*cosf(angle), 0.77f + c*h - s*z, s*h + c*z);
}

void VillageKit_DrawDongSonDrum(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const DsFrame f = {origin, cosf(yawDeg*DEG2RAD), sinf(yawDeg*DEG2RAD)};
    const Texture2D atlas = DsAtlas();
    const Color bronze = VkTint(atlas.id ? WHITE : (Color){158,120,72,255});
    const Color edge = {177,125,65,255};
    // Inclined wooden seat with two cross braces and pegged front stops.
    const float slope = tanf(24.0f*DEG2RAD);
    for (int side = -1; side <= 1; side += 2) {
        const float x = side*0.246f;
        for (int end = -1; end <= 1; end += 2) {
            float z = end*0.30f;
            VkPost(DsPoint(f,x,-0.03f,z), DsPoint(f,x,0.74f-z*slope,z), .047f,.041f,kVkWoodDark);
        }
        VkPost(DsPoint(f,x,.12f,-.30f), DsPoint(f,x,.59f,.30f), .033f,.033f,kVkWood);
        VkPost(DsPoint(f,-.27f,.21f,side*.30f), DsPoint(f,.27f,.21f,side*.30f), .034f,.034f,kVkWood);
        VkBoxTex(origin,f.c,f.s,side*.114f,.55f,.327f,.055f,.16f,.051f,VK_TEX_PLANK,kVkWoodLight);
    }
    VkSlopedBoxTex(origin,f.c,f.s,0,.77f+.39f*slope-.075f,0,.72f,.075f,.78f,
                   VK_TEX_PLANK,kVkWoodLight,-.78f*slope);

    // Radius, axial height, row in the bottom 512 texels. Exactly six boats.
    static const float lathe[][3] = {
        {.347f,0,502}, {.347f,.018f,490}, {.268f,.148f,460}, {.268f,.294f,388},
        {.338f,.348f,359}, {.374f,.409f,221}, {.380f,.462f,105},
        {.362f,.509f,16}, {.369f,.517f,12}, {.369f,.530f,6},
    };
    enum { SIDES = 84 }; // Six samples per ray and fourteen per boat.
    const Vector3 hub = DsDrumPoint(f,0,0,.534f);
    for (int i = 0; i < SIDES; ++i) {
        float a = 2*PI*i/SIDES, b = 2*PI*(i+1)/SIDES;
        // Increasing angle travels towards +Z. Reverse the cap for outward +Y.
        Vector2 uvA = {.5f+.488f*cosf(a), (512+500*sinf(a))/1536};
        Vector2 uvB = {.5f+.488f*cosf(b), (512+500*sinf(b))/1536};
        float u = fabsf((i%6)/3.0f-1), v = fabsf(((i+1)%6)/3.0f-1);
        float ra = 48+73*u*u, rb = 48+73*v*v;
        Vector3 starA = DsDrumPoint(f,a,.369f*ra/500,.530f);
        Vector3 starB = DsDrumPoint(f,b,.369f*rb/500,.530f);
        Vector2 sa = {.5f+ra*cosf(a)/1024,(512+ra*sinf(a))/1536};
        Vector2 sb = {.5f+rb*cosf(b)/1024,(512+rb*sinf(b))/1536};
        VillageBake_EmitTri(atlas,false,hub,(Vector2){.5f,1.0f/3},bronze,
                            starB,sb,bronze,starA,sa,bronze);
        VillageBake_EmitQuad(atlas,false,starA,sa,bronze,starB,sb,bronze,
                             DsDrumPoint(f,b,.369f,.530f),uvB,bronze,
                             DsDrumPoint(f,a,.369f,.530f),uvA,bronze);
        for (size_t j = 1; j < sizeof(lathe)/sizeof(lathe[0]); ++j) {
            const float *lo = lathe[j-1], *hi = lathe[j];
            // The undecorated foot uses continuous metal grain instead of stretching the waist.
            const bool foot = j <= 2;
            DsPanel(foot ? s_tex[VK_TEX_BRONZE_PATINA] : atlas, DsDrumPoint(f,b,lo[0],lo[1]), DsDrumPoint(f,a,lo[0],lo[1]),
                    DsDrumPoint(f,a,hi[0],hi[1]), DsDrumPoint(f,b,hi[0],hi[1]),
                    -6.0f*(i+1)/SIDES, -6.0f*i/SIDES,
                    foot ? lo[1]*3 : (1024+lo[2])/1536, foot ? hi[1]*3 : (1024+hi[2])/1536,
                    foot ? VkTint((Color){210,159,97,255}) : bronze);
        }
    }
    // Four double handles with a gap between the two loops.
    for (int k = 0; k < 4; ++k) {
        for (int side = -1; side <= 1; side += 2) {
            const float a = PI*(.5f*k+.17f) + side*.042f;
            Vector3 prev = DsDrumPoint(f,a,.267f,.21f);
            for (int i = 1; i <= 9; ++i) {
                float t = i/9.0f;
                Vector3 next = DsDrumPoint(f,a,.267f+.09f*t+.092f*sinf(PI*t),.21f+.18f*t);
                VkPost(prev,next,.011f,.011f,edge);
                prev = next;
            }
        }
    }
}

static Vector3 DsRoofPoint(DsFrame f, float w, float d, float t, float side, float drop)
{
    // The ridge projects past the gable. A flatter eave leaves a shaded veranda.
    const float lift = t*t*t*t;
    float eave = 3.32f+.74f*lift;
    float ridge = 3.32f+.34f*d+1.62f*lift;
    return DsPoint(f,t*(w*.5f+1.38f-.60f*fabsf(side)),
                   Lerp(ridge,eave,fabsf(side))-drop,side*(d*.5f+.91f));
}

static void DsThatch(DsFrame f, float w, float d)
{
    const Texture2D straw = s_tex[VK_TEX_THATCH];
    const Color top = VkTint((Color){255,239,197,255});
    const Color underside = VkTint((Color){136,103,73,255});
    const Color fringe = VkTint((Color){200,159,101,255});
    enum { SLICES = 20 };
    for (int i = 0; i < SLICES; ++i) {
        float a = 2.0f*i/SLICES-1, b = 2.0f*(i+1)/SLICES-1;
        VkPost(DsRoofPoint(f,w,d,a,0,0),DsRoofPoint(f,w,d,b,0,0),.118f,.118f,kVkWood);
        for (int s = -1; s <= 1; s += 2) {
            float l = a*s, r = b*s;
            Vector3 p = DsRoofPoint(f,w,d,l,s,0), q = DsRoofPoint(f,w,d,r,s,0);
            Vector3 u = DsRoofPoint(f,w,d,l,0,0), v = DsRoofPoint(f,w,d,r,0,0);
            Vector3 pl = DsRoofPoint(f,w,d,l,s,.24f), ql = DsRoofPoint(f,w,d,r,s,.24f);
            Vector3 ul = DsRoofPoint(f,w,d,l,0,.24f), vl = DsRoofPoint(f,w,d,r,0,.24f);
            const float x0 = a*w*.32f, x1 = b*w*.32f;
            DsPanel(straw,p,q,v,u,x0,x1,d*.41f,0,top);
            DsPanel(straw,ul,vl,ql,pl,x0,x1,0,d*.41f,underside);
            DsPanel(straw,pl,ql,q,p,x0,x1,.21f,0,fringe);
            VkPost(pl,ql,.059f,.059f,kVkWoodDark);
            if (i == SLICES-1 || i == 0) {
                const bool last = i == SLICES-1;
                Vector3 e = last ? q : p, h = last ? v : u;
                VkPost(e,h,.135f,.14f,kVkWoodLight);
                VkPost(last ? ql : pl,last ? vl : ul,.11f,.11f,kVkWood);
            }
            if (i%4 == 0 || i == SLICES-1)
                VkPost(ul,pl,.065f,.065f,kVkWoodDark);
        }
    }
    // Paired carved long-billed bird finials, based on the perched roof bird.
    for (int s = -1; s <= 1; s += 2) {
        Vector3 h = DsRoofPoint(f,w,d,s,0,0);
        DsFrame g = {h,f.c,f.s};
        VkPost(DsPoint(g,-s*.32f,.51f,0),DsPoint(g,0,.24f,0),.018f,.118f,kVkWoodLight);
        VkPost(DsPoint(g,0,.12f,0),DsPoint(g,s*.19f,.61f,0),.095f,.06f,kVkWood);
        VkPost(DsPoint(g,s*.16f,.61f,0),DsPoint(g,s*.68f,.56f,0),.075f,.008f,kVkWoodLight);
    }
}

void VillageKit_DrawDongSonHouse(Vector3 origin, float yawDeg, float width, float depth)
{
    if (!s_ready) VillageKit_Init();
    const DsFrame f = {origin, cosf(yawDeg*DEG2RAD), sinf(yawDeg*DEG2RAD)};
    const float w = Clamp(width,5,16), d = Clamp(depth,3.6f,8);
    const int bays = w > 10 ? 5 : 3;
    const float pitch = w/bays;
    const Texture2D atlas = DsAtlas();
    const Color reed = {237,200,143,255};
    const Color binding = {194,153,86,255};
    VkBoxTex(origin,f.c,f.s,0,1,0,w+.32f,.18f,d+.36f,VK_TEX_PLANK,kVkWoodLight);
    VkBoxTex(origin,f.c,f.s,0,1.18f,-d*.5f,w,2.1f,.09f,VK_TEX_MAT,reed);
    for (int s = -1; s <= 1; s += 2) {
        VkBoxTex(origin,f.c,f.s,s*w*.5f,1.18f,0,.095f,2.16f,d,VK_TEX_MAT,reed);
        VkBoxTex(origin,f.c,f.s,0,.83f,s*d*.5f,w+.52f,.19f,.16f,VK_TEX_PLANK,kVkWoodDark);
        VkBoxTex(origin,f.c,f.s,0,2.92f,s*d*.5f,w+.55f,.21f,.18f,VK_TEX_PLANK,kVkWood);
        for (int i = 0; i <= bays; ++i) {
            float x = i*pitch-w*.5f, z = s*d*.5f;
            Vector3 roof = DsRoofPoint(f,w,d,x/(w*.5f+1.38f-.60f*d/(d+1.82f)),s*d/(d+1.82f),.17f);
            VkPost(DsPoint(f,x,-.31f,z),roof,.14f,.101f,kVkWood);
            VkPost(DsPoint(f,x,2.83f,z),DsPoint(f,x,roof.y-origin.y-.2f,z+s*.62f),
                   .056f,.052f,kVkWoodLight);
            for (int j = 0; j < 2; ++j)
                VkPost(DsPoint(f,x,2.76f+.08f*j,z),DsPoint(f,x,2.81f+.08f*j,z),.12f,.12f,binding);
            if (i == bays) break;
            VkPost(DsPoint(f,x,.24f,z),DsPoint(f,x+pitch*.33f,.98f,z),.051f,.051f,kVkWood);
            VkPost(DsPoint(f,x+pitch,.24f,z),DsPoint(f,x+pitch*.67f,.98f,z),.051f,.051f,kVkWood);
        }
        // Gable king post, tie and paired diagonal braces.
        float endX = s*w*.5f;
        Vector3 apex = DsRoofPoint(f,w,d,endX/(w*.5f+1.38f),0,.19f);
        VkPost(DsPoint(f,endX,3.18f,-d*.5f),DsPoint(f,endX,3.18f,d*.5f),.109f,.109f,kVkWood);
        VkPost(DsPoint(f,endX,3.18f,0),apex,.10f,.085f,kVkWoodLight);
        for (int j = -1; j <= 1; j += 2)
            VkPost(DsPoint(f,endX,3.20f,j*d*.42f),apex,.069f,.069f,kVkWood);
        // Inner front bays are recessed and shaded by a low railing.
        float bw = (w-pitch)*.5f, center = s*(pitch+bw)*.5f;
        VkBoxTex(origin,f.c,f.s,center,1.18f,d*.5f-.68f,bw,2.04f,.08f,VK_TEX_MAT,reed);
        VkBoxTex(origin,f.c,f.s,center,1.18f,d*.5f,bw,.48f,.075f,VK_TEX_PLANK,kVkWood);
        VkBoxTex(origin,f.c,f.s,center,1.69f,d*.5f,bw,.085f,.11f,VK_TEX_PLANK,kVkWoodLight);
        for (int k = 1; k < 9; ++k) {
            float x = center+bw*(k/9.0f-.5f);
            VkBoxTex(origin,f.c,f.s,x,1.17f,d*.5f-.61f,.044f,2.1f,.05f,VK_TEX_BAMBOO,kVkWood);
        }
        float x0 = center-bw*.5f, x1 = center+bw*.5f, z = d*.5f+.041f;
        DsPanel(atlas,DsPoint(f,x0,1.19f,z),DsPoint(f,x1,1.19f,z),
                DsPoint(f,x1,1.65f,z),DsPoint(f,x0,1.65f,z),0,bays-1,.915f,.672f,VkTint(WHITE));
        VkPost(DsPoint(f,s*.56f,0,d*.5f+1.46f),DsPoint(f,s*.56f,1.26f,d*.5f+.16f),
               .065f,.065f,kVkWoodDark);
    }
    for (int j = 0; j < 5; ++j)
        VkBoxTex(origin,f.c,f.s,0,.14f+j*.218f,d*.5f+1.31f-j*.224f,1.26f,.086f,.24f,VK_TEX_PLANK,kVkWoodLight);
    DsThatch(f,w,d);
}

// An open canopy. The platform and passage remain owned by the earthwork kit.
void VillageKit_DrawDongSonCanopy(Vector3 deck, float yawDeg, float width)
{
    if (!s_ready) VillageKit_Init();
    const DsFrame f = {deck, cosf(yawDeg*DEG2RAD), sinf(yawDeg*DEG2RAD)};
    const float w = Clamp(width,5,16);
    DsFrame roof = f;
    roof.origin.y -= 1.14f;
    DsThatch(roof,w,3.2f);
    const Texture2D atlas = DsAtlas();
    for (int s = -1; s <= 1; s += 2) {
        float z = s*1.30f;
        for (int i = -2; i <= 2; ++i) {
            float x = w*i*.25f;
            VkPost(DsPoint(f,x,0,z), DsPoint(f,x,2.66f,z), .105f,.093f,kVkWoodDark);
            for (int k = -1; k <= 1; k += 2) {
                if (abs(i+k) > 2) continue;
                VkPost(DsPoint(f,x,1.56f,z),DsPoint(f,x+k*.70f,2.18f,z),.069f,.06f,kVkWoodLight);
            }
        }
        VkBoxTex(deck,f.c,f.s,0,2.13f,z,w+.6f,.18f,.21f,VK_TEX_PLANK,kVkWood);
        VkBoxTex(deck,f.c,f.s,0,.08f,z,w,.76f,.10f,VK_TEX_PLANK,kVkWoodDark);
        float l = -s*w*.5f, r = -l, outer = z+s*.056f;
        DsPanel(atlas,DsPoint(f,l,.11f,outer),DsPoint(f,r,.11f,outer),
                DsPoint(f,r,.81f,outer),DsPoint(f,l,.81f,outer),0,6,.915f,.672f,VkTint(WHITE));
    }
}

// Three silhouettes represented in the Mả Tre hoard, laid out on a woven mat.
void VillageKit_DrawDongSonPloughshares(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const DsFrame f = {origin,cosf(yawDeg*DEG2RAD),sinf(yawDeg*DEG2RAD)};
    for (int i = -1; i <= 1; i += 2)
        for (int j = -1; j <= 1; j += 2)
            VkPost(DsPoint(f,i*.68f,-.06f,j*.27f),DsPoint(f,i*.68f,.71f,j*.27f),.048f,.044f,kVkWood);
    VkBoxTex(origin,f.c,f.s,0,.68f,0,1.76f,.082f,.84f,VK_TEX_PLANK,kVkWoodLight);
    VkBoxTex(origin,f.c,f.s,0,.762f,0,1.62f,.014f,.72f,VK_TEX_MAT,(Color){194,172,131,255});
    for (int k = 0; k < 3; ++k) {
        float x = (k-1)*.50f;
        const Vector3 center = DsPoint(f,x,.821f,0);
        const Color metal = VkTint((Color){130,111,66,255});
        const Color worn = VkTint((Color){200,153,84,255});
        const Color patina = VkTint((Color){78,106,85,255});
        Vector3 prev = {0};
        for (int j = 0; j <= 24; ++j) {
            float a = 2*PI*j/24;
            float dx = .18f*sinf(a), dz = .235f*cosf(a);
            if (k == 0) {
                dx *= 1-.48f*cosf(a);
                dz += .076f*powf(fmaxf(0,-cosf(a)),10);
            } else if (k == 2) dz = .185f*cosf(a);
            Vector3 point = DsPoint(f,x+dx,.78f,dz);
            if (j > 0) {
                Color rim = fabsf(a-PI) < 1.6f ? patina : worn;
                VillageBake_EmitTri((Texture2D){0},false,center,(Vector2){0},metal,
                                    prev,(Vector2){0},rim,point,(Vector2){0},rim);
            }
            prev = point;
        }
        VkPost(DsPoint(f,x,.817f,.09f),DsPoint(f,x,.818f,-.25f),.014f,.043f,(Color){143,112,62,255});
    }
}
