// maps/toolkit/map_port_kit.c
// Reusable, Map-Agnostic Southern River-Port, Vauban Citadel & Cultural Craft Toolkit.
// Strict C99, backend-agnostic VillageBake_* emitters, zero map-specific hardcoding.
// Textured quads use near-white multipliers; untextured cylinders/spheres use pre-baked
// saturated solid vertex colors so nothing washes white without a texture multiply.

#include "maps/toolkit/map_port_kit.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>

static VillageKitContext s_pkCtx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.5f, -0.7f, -0.4f},
    .directLight = 1.0f,
};

// Textured multipliers
static const Color kPkLaterite    = {208, 186, 174, 255};
static const Color kPkGranite     = {204, 210, 212, 255};
static const Color kPkGraniteDark = {144, 150, 156, 255};
static const Color kPkTileDark    = {124, 130, 136, 255};
static const Color kPkPlaster     = {218, 206, 184, 255};
static const Color kPkWoodTex     = {188, 154, 124, 255};
static const Color kPkWoodTexDark = {132, 102,  82, 255};
static const Color kPkSailTex     = {236, 216, 174, 255};
static const Color kPkBronzeDark  = { 76,  62,  48, 255};
static const Color kPkBronzeRim   = {128,  98,  64, 255};
static const Color kPkEyeWhite    = {232, 226, 212, 255};
static const Color kPkEyeDark     = { 30,  28,  30, 255};

// Pre-baked solid vertex colors for untextured cylinders/spheres/fronds
static const Color kPkWoodSolid     = { 94,  64,  42, 255};
static const Color kPkWoodDarkSolid = { 60,  42,  30, 255};
static const Color kPkHullSolid     = { 78,  48,  34, 255};
static const Color kPkVermilion     = {164,  48,  38, 255};
static const Color kPkGold          = {198, 154,  66, 255};
static const Color kPkIndigo        = { 42,  64,  92, 255};
static const Color kPkGraniteSolid  = {146, 152, 156, 255};
static const Color kPkLanternGlow   = {255, 194,  92, 255};
static const Color kPkFrondDark     = { 44,  96,  52, 255};
static const Color kPkFrondBright   = { 78, 138,  66, 255};

void PortKit_SetContext(const VillageKitContext *ctx)
{
    if (ctx) s_pkCtx = *ctx;
}

static inline Color PkTint(Color c) { return ColorTint(c, s_pkCtx.propTint); }

static inline float PkHash01(unsigned int s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static inline Vector3 PkLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 p)
{
    return (Vector3){
        origin.x + p.x * cosY + p.z * sinY,
        origin.y + p.y,
        origin.z - p.x * sinY + p.z * cosY
    };
}

static inline Vector3 PkRotDir(float cosY, float sinY, Vector3 n)
{
    return (Vector3){n.x * cosY + n.z * sinY, n.y, -n.x * sinY + n.z * cosY};
}

static void PkQuad(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                   Vector2 uva, Vector2 uvb, Vector2 uvc, Vector2 uvd,
                   Vector3 normal, Color baseColor)
{
    const Color col = VillageKit_FaceTint(PkTint(baseColor), normal);
    VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
}

static void PkBox(Vector3 origin, float cosY, float sinY,
                  float x, float y, float z, float w, float h, float d,
                  VillageKitTexId texId, Color color)
{
    if (w <= 0.005f || h <= 0.005f || d <= 0.005f) return;
    const Texture2D tex = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(texId);
    const float inv = tex.id ? (1.0f / fmaxf(VillageKit_GetArchTexMeters(texId), 0.25f)) : 1.0f;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const Vector3 p000 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z - hd});
    const Vector3 p100 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z - hd});
    const Vector3 p101 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z + hd});
    const Vector3 p001 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z + hd});
    const Vector3 p010 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z - hd});
    const Vector3 p110 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z - hd});
    const Vector3 p111 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z + hd});
    const Vector3 p011 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z + hd});

    const float uW = w * inv, uD = d * inv, uH = h * inv;
    PkQuad(tex, p001, p101, p111, p011, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){0,0,1}), color);
    PkQuad(tex, p100, p000, p010, p110, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){0,0,-1}), color);
    PkQuad(tex, p101, p100, p110, p111, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){1,0,0}), color);
    PkQuad(tex, p000, p001, p011, p010, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){-1,0,0}), color);
    PkQuad(tex, p011, p111, p110, p010, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uD}, (Vector2){0,uD},
           (Vector3){0,1,0}, color);
}

static void PkPost(Vector3 origin, float cosY, float sinY,
                   Vector3 a, Vector3 b, float rBot, float rTop, int sides, Color color)
{
    VillageBake_EmitCylinderEx(PkLocalToWorld(origin, cosY, sinY, a),
                               PkLocalToWorld(origin, cosY, sinY, b),
                               rBot, rTop, sides, PkTint(color));
}

// Derive face lighting and metre-scaled UVs from local geometry.
static void PkPanel(Vector3 o, float c, float s, Vector3 a, Vector3 b, Vector3 e, Vector3 f,
                    VillageKitTexId id, Color tint, float u, float v)
{
    const Vector3 edge = Vector3Subtract(b, a);
    const Vector3 side = Vector3Subtract(f, a);
    const Vector3 normal = Vector3Normalize(Vector3CrossProduct(edge, side));
    const float inv = 1.0f / VillageKit_GetArchTexMeters(id);
    const float width = Vector3Length(edge);
    const float next = Vector3Length(Vector3Subtract(e, f));
    const float vEnd = (v + Vector3Length(side)) * inv;
    const float du = (width - next) * 0.5f;
    const Texture2D tex = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(id);
    PkQuad(tex, PkLocalToWorld(o,c,s,a), PkLocalToWorld(o,c,s,b),
           PkLocalToWorld(o,c,s,e), PkLocalToWorld(o,c,s,f),
           (Vector2){u*inv,v*inv}, (Vector2){(u+width)*inv,v*inv},
           (Vector2){(u+du+next)*inv,vEnd}, (Vector2){(u+du)*inv,vEnd},
           PkRotDir(c,s,normal), tint);
}

static void PkLantern(Vector3 o, float c, float s, float x, float y, float z, float r)
{
    const float mid = y - r * 1.95f;
    const Color silk = s_pkCtx.nightFactor > 0.5f ? kPkLanternGlow : kPkVermilion;
    PkPost(o,c,s,(Vector3){x,y,z},(Vector3){x,mid+r,z},0.025f,0.025f,6,kPkBronzeDark);
    VillageBake_EmitSphereEx(PkLocalToWorld(o,c,s,(Vector3){x,mid,z}), r, 7, 12, PkTint(silk));
    for (int sign = -1; sign <= 1; sign += 2) {
        const float ring = mid + sign * r * 0.91f;
        PkPost(o,c,s,(Vector3){x,ring-0.035f,z},(Vector3){x,ring+0.035f,z},
               r*0.58f,r*0.58f,8,kPkGold);
    }
    PkPost(o,c,s,(Vector3){x,mid-r,z},(Vector3){x,mid-r*1.87f,z},0.024f,0.062f,8,kPkVermilion);
}

// A raised gilt boss with opposing geometric brackets keeps the panel
// legible at distance without inventing lettering for historical buildings.
static void PkPlaque(Vector3 o, float c, float s, float y, float z, float w, int face, Color lacquer)
{
    const float front = z+face*0.09f;
    PkBox(o,c,s,0,y-0.25f,z,w,0.50f,0.14f,VK_TEX_PLANK,kPkWoodTex);
    PkBox(o,c,s,0,y-0.20f,z+face*0.055f,w-0.13f,0.40f,0.08f,VK_TEX_LACQUER,lacquer);
    for (int i = -1; i <= 1; i += 2) {
        PkPost(o,c,s,(Vector3){-w*0.49f,y+i*0.212f,front},(Vector3){w*0.49f,y+i*0.212f,front},
               0.026f,0.026f,8,kPkGold);
        PkPost(o,c,s,(Vector3){i*w*0.47f,y-0.21f,front},(Vector3){i*w*0.47f,y+0.21f,front},
               0.028f,0.028f,8,kPkGold);
        PkPost(o,c,s,(Vector3){i*0.36f,y,front},(Vector3){i*w*0.38f,y,front},
               0.034f,0.02f,8,kPkGold);
        for (int j = -1; j <= 1; j += 2)
            PkPost(o,c,s,(Vector3){i*0.31f,y,front},(Vector3){i*0.47f,y+j*0.11f,front},
                   0.03f,0.02f,8,kPkGold);
    }
    PkPost(o,c,s,(Vector3){0,y,front},(Vector3){0,y,front+face*0.05f},0.165f,0.150f,8,kPkGold);
    PkPost(o,c,s,(Vector3){0,y,front+face*0.04f},(Vector3){0,y,front+face*0.07f},
           0.093f,0.078f,8,kPkBronzeRim);
}

// All four slopes meet at a common hip curve. A small ridge width lets the
// last course of tiles end under a cap without emitting zero-area triangles.
static Vector3 PkRoofPoint(float hw, float hd, float rise, int face, float along, float t)
{
    const float span = Lerp(hw, fmaxf(0.18f, hw - hd * 0.76f), t);
    const float depth = Lerp(hd, 0.06f, t);
    const float bend = along * along;
    const float lift = 0.22f * rise * bend * bend * (1.0f - t) * (1.0f - t);
    const float y = rise * t * (0.64f + 0.36f*t) + lift;
    const float sign = face < 2 ? 1.0f : -1.0f;
    if (face & 1) return (Vector3){sign * span, y, -sign * along * depth};
    return (Vector3){sign * along * span, y, sign * depth};
}

static void PkHippedRoof(Vector3 origin, float c, float s,
                         float cx, float baseY, float cz, float w, float d, float rise, Color roofCol)
{
    const Vector3 o = PkLocalToWorld(origin,c,s,(Vector3){cx,baseY,cz});
    const float hw = w*0.5f, hd = d*0.5f;
    const float ridge = fmaxf(0.18f, hw - hd*0.76f);
    // Close the underside above the wall plates. Carry the eaves on exposed
    // rafters from the ceiling to the lower lip of each sloping face.
    const float x = hw*0.71f, z = hd*0.70f;
    const float seat = -0.085f;
    PkBox(o,c,s,0,seat,0,x*2,0.20f*rise,2*z,VK_TEX_PLANK,kPkWoodTexDark);
    PkPanel(o,c,s,(Vector3){-x,seat,-z},(Vector3){x,seat,-z},(Vector3){x,seat,z},
            (Vector3){-x,seat,z},VK_TEX_PLANK,kPkWoodTexDark,0,0);
    const Texture2D tile = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_TILE_NOSE);
    const float inv = 1.0f/VillageKit_GetArchTexMeters(VK_TEX_TILE_NOSE);
    const Vector3 down = {0,-0.16f,0};
    for (int face = 0; face < 4; ++face) {
        const int cols = (face & 1) ? 8 : 14;
        const float du = face < 2 ? inv : -inv;
        const float dv = inv*hypotf(rise,(face & 1) ? hw-ridge : hd)*0.2f;
        for (int i = 0; i < cols; ++i) {
            const float l = 2.0f*i/cols - 1.0f, r = 2.0f*(i+1)/cols - 1.0f;
            Vector3 a = PkRoofPoint(hw,hd,rise,face,l,0);
            Vector3 b = PkRoofPoint(hw,hd,rise,face,r,0);
            PkPanel(o,c,s,Vector3Add(a,down),Vector3Add(b,down),b,a,VK_TEX_PLANK,kPkWoodTexDark,0,0);
            PkPost(o,c,s,a,b,0.053f,0.053f,8,kPkBronzeRim);
            Vector3 start = {a.x*0.66f,seat,a.z*0.66f};
            PkPost(o,c,s,start,Vector3Add(a,down),0.083f,0.058f,8,kPkWoodSolid);
            float v = 0;
            for (int k = 1; k <= 5; ++k) {
                const Vector3 f = PkRoofPoint(hw,hd,rise,face,l,k*0.2f);
                const Vector3 e = PkRoofPoint(hw,hd,rise,face,r,k*0.2f);
                const Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b,a),Vector3Subtract(f,a)));
                PkQuad(tile,PkLocalToWorld(o,c,s,a),PkLocalToWorld(o,c,s,b),PkLocalToWorld(o,c,s,e),
                       PkLocalToWorld(o,c,s,f),(Vector2){du*((face&1) ? -a.z : a.x),dv*(k-1)},
                       (Vector2){du*((face&1) ? -b.z : b.x),dv*(k-1)},
                       (Vector2){du*((face&1) ? -e.z : e.x),dv*k},
                       (Vector2){du*((face&1) ? -f.z : f.x),dv*k},PkRotDir(c,s,n),roofCol);
                PkPanel(o,c,s,Vector3Add(b,down),Vector3Add(a,down),Vector3Add(f,down),
                        Vector3Add(e,down),VK_TEX_PLANK,kPkWoodTexDark,0,v);
                if (!i) PkPost(o,c,s,a,f,0.115f,0.115f,8,kPkGraniteSolid);
                v += Vector3Length(Vector3Subtract(f,a));
                a = f;
                b = e;
            }
        }
    }
    PkBox(o,c,s,0,rise-0.16f,0,2*ridge,0.29f,0.30f,VK_TEX_STONE,kPkGranite);
    PkPost(o,c,s,(Vector3){-ridge,rise+0.13f,0},(Vector3){ridge,rise+0.13f,0},0.13f,0.13f,8,kPkBronzeRim);
    for (int i = -1; i <= 1; i += 2) {
        const Vector3 end = {i*(ridge+0.31f),rise+0.25f,0};
        PkPost(o,c,s,(Vector3){i*ridge,rise+0.12f,0},end,0.17f,0.115f,8,kPkGraniteSolid);
        PkPost(o,c,s,end,(Vector3){i*(ridge+0.45f),rise+0.53f,0},0.115f,0.025f,8,kPkGold);
    }
}

// Full-depth elliptical barrel, with segmented granite voussoirs proud of
// the brick spandrel on both faces. No trim projects into the clear width.
static void PkVault(Vector3 o, float c, float s, float radius, float h, float depth, unsigned seed)
{
    const int count = 19;
    const float spring = h-2.12f;
    for (int i = 0; i < count; ++i) {
        const float a = PI*(i/(float)count-0.5f);
        const float b = PI*((i+1)/(float)count-0.5f);
        const float x0 = sinf(a)*radius, y0 = spring + cosf(a)*1.42f;
        const float x1 = sinf(b)*radius, y1 = spring + cosf(b)*1.42f;
        const float dz = depth*0.5f;
        PkPanel(o,c,s,(Vector3){x0,y0,-dz},(Vector3){x1,y1,-dz},(Vector3){x1,y1,dz},
                (Vector3){x0,y0,dz},VK_TEX_LATERITE,kPkGraniteDark,x0,0);
        const float relief = i == count/2 ? 0.64f : 0.43f;
        const Color stone = PkHash01(seed+i) < 0.28f ? kPkGranite : kPkEyeWhite;
        for (int sign = -1; sign <= 1; sign += 2) {
            const float f = sign*dz;
            const float z = f + sign*(0.19f + 0.06f * PkHash01(seed + i*9u));
            const Vector3 l = {sign*x0,y0,f}, r = {sign*x1,y1,f};
            PkPanel(o,c,s,l,r,(Vector3){r.x,h,f},(Vector3){l.x,h,f},VK_TEX_LATERITE,kPkLaterite,x0,y0);
            const Vector3 p = {l.x,y0,z}, q = {r.x,y1,z};
            const Vector3 u = {sign*sinf(a)*(radius+relief),y0+cosf(a)*relief,z};
            const Vector3 v = {sign*sinf(b)*(radius+relief),y1+cosf(b)*relief,z};
            PkPanel(o,c,s,p,q,v,u,VK_TEX_STONE,stone,x0,y0);
            PkPanel(o,c,s,l,r,q,p,VK_TEX_STONE,kPkGraniteDark,x0,0);
            PkPanel(o,c,s,u,v,(Vector3){v.x,v.y,f},(Vector3){u.x,u.y,f},VK_TEX_STONE,stone,x0,0);
            // Close exposed ends at changes of relief.
            PkPanel(o,c,s,l,p,u,(Vector3){u.x,u.y,f},VK_TEX_STONE,kPkGraniteDark,0,0);
            PkPanel(o,c,s,q,r,(Vector3){v.x,v.y,f},v,VK_TEX_STONE,kPkGraniteDark,0,0);
        }
    }
}

void PortKit_DrawVaubanGate(Vector3 origin, float yawDeg, float clearWidth,
                            float height, unsigned int seed)
{
    const float cw = fmaxf(clearWidth,4.4f);
    const float h = fmaxf(height,4.8f);
    const float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    const float d = 7.4f, totalW = cw+6.4f;
    PkVault(origin,c,s,cw*0.5f,h,d,seed);
    for (int side = -1; side <= 1; side += 2) {
        const float px = side * (cw*0.5f+1.6f);
        PkBox(origin,c,s,px,-1.5f,0,3.2f,1.5f+h,d,VK_TEX_LATERITE,kPkLaterite);
        PkBox(origin,c,s,px+side*0.15f,-1.5f,0,3.5f,2.2f,d+0.63f,VK_TEX_STONE,kPkGraniteDark);
        for (int sign = -1; sign <= 1; sign += 2) {
            const float z = sign * d*0.5f;
            // Interlocking jambs and corner quoins, staggered across courses.
            for (int row = 0; row < 10; ++row) {
                const float w = row & 1 ? 0.61f : 0.82f;
                const float rh = (h-0.7f)*0.1f;
                PkBox(origin,c,s,side*(totalW*0.5f-w*0.5f),0.7f+row*rh,z,w,rh-0.016f,0.35f,
                      VK_TEX_STONE,kPkGranite);
                const float jh = (h-2.82f)/6;
                if (row < 6)
                    PkBox(origin,c,s,side*(cw*0.5f+w*0.38f),0.7f+row*jh,z,w*0.76f,jh-0.014f,
                          0.44f,VK_TEX_STONE,kPkEyeWhite);
            }
            const float x = side * (cw*0.5f+0.47f);
            PkBox(origin,c,s,x,h-2.30f,z,0.94f,0.18f,0.58f,VK_TEX_STONE,kPkGranite);
            PkBox(origin,c,s,px,h-1.68f,z+sign*0.34f,0.16f,0.17f,0.93f,VK_TEX_PLANK,kPkWoodTexDark);
            PkLantern(origin,c,s,px,h-1.66f,z+sign*0.68f,0.30f);
        }
    }
    PkBox(origin,c,s,0,h,0,totalW+0.30f,0.46f,d+0.22f,VK_TEX_LATERITE,kPkLaterite);
    PkBox(origin,c,s,0,h+0.46f,0,totalW+0.86f,0.35f,d+0.68f,VK_TEX_STONE,kPkGranite);
    const float py = h+0.81f, ph = 2.81f, pw = cw+2.85f;
    PkBox(origin,c,s,0,py,0,pw,0.33f,4.8f,VK_TEX_STONE,kPkGraniteDark);
    PkBox(origin,c,s,0,py+0.33f,0,pw*0.86f,ph-0.33f,3.86f,VK_TEX_WALL,kPkPlaster);
    for (int sign = -1; sign <= 1; sign += 2) {
        const float wz = sign*1.96f;
        PkBox(origin,c,s,0,h-0.05f,sign*3.95f,2.6f,0.67f,0.38f,VK_TEX_STONE,kPkEyeWhite);
        PkPlaque(origin,c,s,h+0.28f,sign*4.17f,2.38f,sign,kPkIndigo);
        for (int i = -1; i <= 1; ++i) {
            const float x = i*pw*0.28f;
            const float sill = py + (i ? 0.87f : 0.33f);
            const float panel = py+2.36f-sill;
            PkBox(origin,c,s,x,sill,wz,1.6f,panel,0.14f,VK_TEX_PLANK,kPkWoodTexDark);
            for (int k = -3; k <= 3; ++k)
                PkBox(origin,c,s,x+k*0.21f,sill,wz+sign*0.11f,0.058f,panel,0.10f,VK_TEX_PLANK,kPkWoodTex);
            PkBox(origin,c,s,x,sill,wz+sign*0.13f,1.73f,0.12f,0.22f,VK_TEX_STONE,kPkGranite);
        }
        for (int i = -3; i <= 3; i += 2) {
            const float x = i*pw*0.15f, z = sign*2.25f;
            PkPost(origin,c,s,(Vector3){x,py+0.3f,z},(Vector3){x,py+ph,z},0.15f,0.13f,8,kPkVermilion);
            PkBox(origin,c,s,x,py+ph-0.42f,z,0.62f,0.16f,0.58f,VK_TEX_PLANK,kPkWoodTex);
            PkBox(origin,c,s,x,py+ph-0.26f,z,0.30f,0.25f,1.76f,VK_TEX_PLANK,kPkWoodTexDark);
        }
        PkBox(origin,c,s,0,py+ph-0.24f,sign*2.34f,pw+1.1f,0.28f,0.3f,VK_TEX_PLANK,kPkWoodTexDark);
        // Crenellated parapet with a low intervening breastwork.
        PkBox(origin,c,s,0,py,sign*3.58f,totalW+0.1f,0.34f,0.51f,VK_TEX_LATERITE,kPkLaterite);
        for (int i = -4; i <= 4; ++i) {
            float x = i*(totalW-1.08f)/8;
            PkBox(origin,c,s,x,py+0.34f,sign*3.58f,0.91f,0.47f,0.49f,VK_TEX_STONE,kPkGranite);
            PkBox(origin,c,s,x,py+0.81f,sign*3.58f,1.03f,0.11f,0.57f,VK_TEX_STONE,kPkEyeWhite);
        }
        PkBox(origin,c,s,sign*(totalW*0.5f-0.21f),py,0,0.42f,0.52f,6.65f,VK_TEX_STONE,kPkGranite);
    }
    PkHippedRoof(origin,c,s,0,py+ph,0,pw+3.0f,7.75f,2.25f,kPkTileDark);
}

// The same cross-section drives deck, planked sides and raised gunwales.
// Taper and sheer are strongest at the ends, leaving a flat cargo deck.
static Vector3 PkHullPoint(float length, float width, float t, float side)
{
    const float lift = fmaxf(0.0f, (fabsf(t)-0.65f)/0.35f);
    const float halfW = width * (0.49f - 0.46f*t*t*t*t);
    return (Vector3){halfW*side, 0.31f + (t > 0 ? 1.10f : 0.87f)*lift*lift, length*t*0.54f};
}

static void PkCargoHull(Vector3 o, float c, float s, float length, float width)
{
    for (int i = 0; i < 20; ++i) {
        const float t0 = (i-10)*0.1f, t1 = (i-9)*0.1f;
        PkPanel(o,c,s,PkHullPoint(length,width,t1,-1),PkHullPoint(length,width,t1,1),
                PkHullPoint(length,width,t0,1),PkHullPoint(length,width,t0,-1),
                VK_TEX_PLANK,kPkWoodTex,0,-t1*length*0.54f);
        for (int sign = -1; sign <= 1; sign += 2) {
            Vector3 a = PkHullPoint(length,width,sign*t0,sign);
            Vector3 b = PkHullPoint(length,width,sign*t1,sign);
            const Vector3 up = {0,0.40f,0};
            const Vector3 l = Vector3Add(a,up), r = Vector3Add(b,up);
            const Color trim = fabsf(t0+t1)>1.25f ? kPkVermilion : kPkWoodTex;
            PkPanel(o,c,s,b,a,l,r,VK_TEX_PLANK,trim,-t1*length*0.54f,0);
            PkPanel(o,c,s,a,b,r,l,VK_TEX_PLANK,kPkWoodTexDark,t0*length*0.54f,0);
            PkPost(o,c,s,l,r,0.068f,0.068f,8,kPkHullSolid);
            PkPost(o,c,s,a,b,0.038f,0.038f,6,kPkBronzeRim);
            const Vector3 keelA = {a.x*0.56f,-0.56f,a.z*0.87f};
            const Vector3 keelB = {b.x*0.56f,-0.56f,b.z*0.87f};
            PkPanel(o,c,s,keelB,keelA,a,b,VK_TEX_PLANK,kPkWoodTexDark,-t1*length*0.54f,0);
            if (i == 18 && sign > 0) {
                for (int j = -1; j <= 1; j += 2) {
                    const Vector3 eye = {j*a.x,a.y+0.19f,a.z};
                    VillageBake_EmitSphereEx(PkLocalToWorld(o,c,s,eye),0.16f,6,10,PkTint(kPkEyeWhite));
                    const Vector3 pupil = Vector3Add(eye,(Vector3){j*0.116f,0,0.068f});
                    VillageBake_EmitSphereEx(PkLocalToWorld(o,c,s,pupil),0.09f,6,8,PkTint(kPkEyeDark));
                }
            }
        }
    }
    for (int sign = -1; sign <= 1; sign += 2) {
        const Vector3 a = PkHullPoint(length,width,sign,-sign);
        const Vector3 b = PkHullPoint(length,width,sign,sign);
        PkPanel(o,c,s,(Vector3){a.x*0.56f,-0.56f,a.z*0.87f},(Vector3){b.x*0.56f,-0.56f,b.z*0.87f},
                b,a,VK_TEX_PLANK,kPkWoodTexDark,0,0);
        PkBox(o,c,s,0,a.y,a.z,width*0.075f,0.54f,0.15f,VK_TEX_LACQUER,kPkVermilion);
        PkPost(o,c,s,(Vector3){0,a.y+0.5f,a.z},(Vector3){0,a.y+0.82f,a.z+sign*0.26f},
               0.11f,0.06f,8,kPkBronzeRim);
    }
}

// Woven barrel canopy with bent bamboo ribs and open ends.
static void PkCanopy(Vector3 o, float c, float s, float length, float width)
{
    const float front = 0.035f*length, back = -0.327f*length;
    const float radius = 0.36f*width;
    for (int i = 0; i < 10; ++i) {
        const float t = i*PI*0.1f, u = (i+1)*PI*0.1f;
        const Vector3 a = {-radius*cosf(t),0.67f+radius*sinf(t),back};
        const Vector3 b = {a.x,a.y,front};
        const Vector3 f = {-radius*cosf(u),0.67f+radius*sinf(u),back};
        const Vector3 e = {f.x,f.y,front};
        PkPanel(o,c,s,a,b,e,f,VK_TEX_MAT,kPkSailTex,0,t*radius);
        PkPanel(o,c,s,b,a,f,e,VK_TEX_MAT,kPkWoodTex,0,t*radius);
        for (int j = 0; j <= 4; ++j) {
            const float z = Lerp(back,front,j*0.25f);
            PkPost(o,c,s,(Vector3){a.x,a.y,z},(Vector3){f.x,f.y,z},0.038f,0.038f,6,kPkWoodDarkSolid);
        }
    }
    for (int sign = -1; sign <= 1; sign += 2)
        PkBox(o,c,s,sign*radius,0.29f,(front+back)*0.5f,0.14f,0.40f,front-back,VK_TEX_PLANK,kPkWoodTex);
}

void PortKit_DrawRiverJunk(Vector3 origin, float yawDeg, float length, float width,
                           float waterY, bool hasSail, unsigned int seed)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float L = fmaxf(length, 8.0f);
    const float W = fmaxf(width, 2.6f);
    const Vector3 hull = {origin.x, waterY + 0.12f, origin.z};

    PkCargoHull(hull,cosY,sinY,L,W);
    PkCanopy(hull,cosY,sinY,L,W);

    // Tall central mast & optional hoisted bamboo-battened junk sail
    const float mastH = L * 0.78f;
    PkPost(hull, cosY, sinY, (Vector3){0.0f, 0.1f, L * 0.10f}, (Vector3){0.0f, mastH, L * 0.10f},
           0.16f, 0.09f, 8, kPkWoodDarkSolid);
    for (int sign = -1; sign <= 1; sign += 2) {
        const Vector3 stay = PkHullPoint(L,W,sign*0.9f,1.0f);
        PkPost(hull,cosY,sinY,(Vector3){0,mastH-0.11f,L*0.10f},stay,
               0.024f,0.026f,6,kPkWoodDarkSolid);
    }
    if (hasSail) {
        const Texture2D matTex = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_MAT);
        const float sailWBase = W * 1.72f;
        const float sBot = 1.95f, sTop = mastH - 0.55f;
        // Ribbed horizontal battens & tapered curved junk-sail silhouette (buồm lá dơi)
        for (int b = 0; b <= 5; ++b) {
            const float t = (float)b / 5.0f;
            const float by = Lerp(sBot, sTop, t);
            const float halfW = sailWBase * 0.50f * (0.78f + 0.26f * sinf(t * PI) - 0.18f * t);
            const float billow = 0.15f + 0.62f * sinf(t * PI);
            PkPost(hull, cosY, sinY, (Vector3){-halfW, by, L * 0.10f + billow},
                   (Vector3){halfW, by, L * 0.10f + billow}, 0.045f, 0.045f, 6, kPkWoodSolid);
            PkPost(hull,cosY,sinY,(Vector3){0,by,L*0.10f},(Vector3){0,by,L*0.10f+billow},
                   0.04f,0.04f,6,kPkWoodDarkSolid);
            if (b < 5) {
                const float t1 = (float)(b + 1) / 5.0f;
                const float by1 = Lerp(sBot, sTop, t1);
                const float halfW1 = sailWBase * 0.50f * (0.78f + 0.26f * sinf(t1 * PI) - 0.18f * t1);
                const float b1 = 0.15f + 0.62f * sinf(t1 * PI);
                const Vector3 q0 = PkLocalToWorld(hull, cosY, sinY, (Vector3){-halfW, by,  L * 0.10f + billow});
                const Vector3 q1 = PkLocalToWorld(hull, cosY, sinY, (Vector3){ halfW, by,  L * 0.10f + billow});
                const Vector3 q2 = PkLocalToWorld(hull, cosY, sinY, (Vector3){ halfW1, by1, L * 0.10f + b1});
                const Vector3 q3 = PkLocalToWorld(hull, cosY, sinY, (Vector3){-halfW1, by1, L * 0.10f + b1});
                PkQuad(matTex, q0, q1, q2, q3, (Vector2){0,0}, (Vector2){1.4f,0}, (Vector2){1.3f,0.55f}, (Vector2){0.1f,0.55f},
                       PkRotDir(cosY, sinY, (Vector3){0,0,1}), kPkSailTex);
                PkQuad(matTex, q1, q0, q3, q2, (Vector2){0,0}, (Vector2){1.4f,0}, (Vector2){1.3f,0.55f}, (Vector2){0.1f,0.55f},
                       PkRotDir(cosY, sinY, (Vector3){0,0,-1}), kPkSailTex);
            }
        }
    }
    PkBox(hull,cosY,sinY,0,0.31f,L*0.28f,W*0.48f,0.67f,L*0.14f,VK_TEX_PLANK,kPkWoodTex);
    // Mooring pole pinned into riverbed
    const float side = (PkHash01(seed + 7u) > 0.5f) ? 1.0f : -1.0f;
    PkPost(hull,cosY,sinY,PkHullPoint(L,W,0.42f,side),(Vector3){side*W*0.58f,1.22f,L*0.28f},
           0.03f,0.03f,6,kPkBronzeRim);
    PkPost(hull, cosY, sinY, (Vector3){side * (W * 0.58f), -2.5f, L * 0.28f},
           (Vector3){side * (W * 0.58f), 1.85f, L * 0.28f}, 0.08f, 0.06f, 6, kPkWoodDarkSolid);
}

void PortKit_DrawShipyardSlipway(Vector3 origin, float yawDeg, float waterY, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float drop = waterY - origin.y; // negative when bank is above water

    // Heavy timber launch skids sloping from bank down into the river (+Z)
    for (int s = -1; s <= 1; s += 2) {
        const float sx = (float)s * 1.45f;
        PkPost(origin, cosY, sinY, (Vector3){sx, 0.14f, -4.5f},
               (Vector3){sx, drop - 0.35f, 6.2f}, 0.16f, 0.14f, 6, kPkWoodDarkSolid);
    }
    for (int k = 0; k < 6; ++k) {
        const float t = (float)k / 5.0f;
        const float rz = Lerp(-4.2f, 5.2f, t);
        const float ry = Lerp(0.14f, drop - 0.35f, (rz + 4.5f)/10.7f);
        PkBox(origin, cosY, sinY, 0.0f, ry - 0.10f, rz, 3.8f, 0.20f, 0.32f, VK_TEX_PLANK, kPkWoodTexDark);
        if (rz < 3.5f && ry < 0.15f)
            PkBox(origin,cosY,sinY,0,ry+0.08f,rz,0.69f,0.17f-ry,0.30f,VK_TEX_PLANK,kPkWoodTex);
    }
    // Diagonal shores tie the exposed keel to the slipway where the bank falls away.
    for (int sign = -1; sign <= 1; sign += 2) {
        for (int j = 1; j <= 4; ++j) {
            const float z = -4.2f + j*1.88f;
            const float y = Lerp(0.14f,drop-0.35f,(z+4.5f)/10.7f);
            PkPost(origin,cosY,sinY,(Vector3){sign*1.45f,y,z},
                   (Vector3){sign*0.09f,0.53f,z},0.088f,0.075f,8,kPkWoodDarkSolid);
        }
    }
    // Half-built wooden vessel skeleton on keel blocks (keel + 9 curved ribs + lower hull strakes)
    PkBox(origin, cosY, sinY, 0.0f, 0.25f, -0.8f, 0.34f, 0.42f, 8.6f, VK_TEX_PLANK, kPkWoodTexDark);
    for (int i = 0; i < 9; ++i) {
        const float u = -1.0f + 2.0f * ((float)i / 8.0f);
        const float z = -0.8f + u * 3.8f;
        const float w = 1.65f * (1.0f - 0.55f * u * u);
        for (int s = -1; s <= 1; s += 2) {
            PkPost(origin, cosY, sinY, (Vector3){0.0f, 0.45f, z},
                   (Vector3){(float)s * w, 1.35f, z}, 0.09f, 0.08f, 6, kPkWoodSolid);
            PkPost(origin, cosY, sinY, (Vector3){(float)s * w, 1.35f, z},
                   (Vector3){(float)s * (w + 0.18f), 2.35f, z}, 0.08f, 0.07f, 6, kPkWoodSolid);
        }
    }
    // Follow the ribs, including the narrower bow and stern stations.
    for (int sign = -1; sign <= 1; sign += 2) {
        for (int i = 0; i < 8; ++i) {
            const float u = sign*(i*0.25f-1), v = sign*((i+1)*0.25f-1);
            const float z0 = -0.8f + u*3.8f, z1 = -0.8f + v*3.8f;
            const float x0 = sign*1.65f*(1.0f-0.55f*u*u);
            const float x1 = sign*1.65f*(1.0f-0.55f*v*v);
            const Vector3 a = {x0*0.33f,0.75f,z0}, b = {x1*0.33f,0.75f,z1};
            const Vector3 e = {x1,1.35f,z1}, f = {x0,1.35f,z0};
            PkPanel(origin,cosY,sinY,b,a,f,e,VK_TEX_PLANK,kPkWoodTex,-z1,0);
            PkPanel(origin,cosY,sinY,a,b,e,f,VK_TEX_PLANK,kPkWoodTexDark,z0,0);
            PkPost(origin,cosY,sinY,e,f,0.063f,0.063f,6,kPkWoodDarkSolid);
        }
    }
    // Stacked hull timbers & caulking barrel beside slipway
    for (int j = 0; j < 3; ++j) {
        const float base = fminf(-0.28f,drop-0.25f);
        PkBox(origin,cosY,sinY,3.3f,base,-3.6f+j*2.0f,0.90f,0.05f-base,0.31f,VK_TEX_PLANK,kPkWoodTexDark);
    }
    for (int row = 0; row < 3; ++row) {
        PkBox(origin, cosY, sinY, 3.3f, 0.04f + (float)row * 0.20f, -1.6f, 0.72f, 0.20f, 4.8f-row*0.14f,
              VK_TEX_PLANK, (row & 1) ? kPkWoodTex : kPkWoodTexDark);
    }
    VillageBake_EmitCylinder(PkLocalToWorld(origin, cosY, sinY, (Vector3){-2.8f, 0.02f, -2.5f}),
                             0.38f, 0.34f, 0.86f, 10, PkTint(kPkWoodDarkSolid));
}

// A shared party wall climbs above the adjacent tiled gables in three steps.
// The taller center section conceals the joint even for mismatched bay heights.
static void PkPartyWall(Vector3 o, float c, float s, float x)
{
    PkBox(o,c,s,x,0.26f,-0.25f,0.30f,5.78f,5.94f,VK_TEX_LATERITE,kPkLaterite);
    for (int j = 0; j < 4; ++j) {
        const float y = 6.04f + j*0.62f;
        const float depth = 6.85f - j*1.46f;
        PkBox(o,c,s,x,y,-0.25f,0.32f,0.5f,depth,VK_TEX_WALL,kPkPlaster);
        PkBox(o,c,s,x,y+0.5f,-0.25f,0.40f,0.12f,depth+0.17f,VK_TEX_TILE_NOSE,kPkTileDark);
    }
}

static void PkShopRoof(Vector3 o, float c, float s, float h, float rise, Color tile)
{
    const Vector3 down = {0,-0.14f,0};
    for (int side = -1; side <= 1; side += 2) {
        Vector3 a = {-side*1.966f,h,-0.25f+side*3.61f};
        Vector3 b = {-a.x,h,a.z};
        PkPanel(o,c,s,Vector3Add(a,down),Vector3Add(b,down),b,a,VK_TEX_PLANK,kPkWoodTex,0,0);
        float v = 0.0f;
        for (int j = 1; j <= 5; ++j) {
            const float t = 0.2f*j;
            const Vector3 f = {a.x,h+rise*t*(0.65f+0.35f*t),-0.25f+side*3.61f*(1.0f-t)};
            const Vector3 e = {b.x,f.y,f.z};
            PkPanel(o,c,s,a,b,e,f,VK_TEX_TILE_NOSE,tile,0,v);
            PkPanel(o,c,s,Vector3Add(b,down),Vector3Add(a,down),Vector3Add(f,down),
                    Vector3Add(e,down),VK_TEX_PLANK,kPkWoodTexDark,0,v);
            v += Vector3Length(Vector3Subtract(f,a));
            a = f;
            b = e;
        }
    }
    PkBox(o,c,s,0,h+rise-0.10f,-0.25f,4.0f,0.26f,0.32f,VK_TEX_STONE,kPkGranite);
}

void PortKit_DrawShophouseRow(Vector3 origin, float yawDeg, int bays, unsigned int seed)
{
    const int n = (bays < 2) ? 2 : (bays > 5 ? 5 : bays);
    const float bayW = 4.2f, totalW = n * bayW;
    const float c = cosf(yawDeg * DEG2RAD), s = sinf(yawDeg * DEG2RAD);
    PkBox(origin,c,s,0,-0.42f,0,totalW+0.4f,0.68f,8.0f,VK_TEX_STONE,kPkGranite);
    PkBox(origin,c,s,0,0.26f,-0.65f,totalW,3.10f,4.90f,VK_TEX_WALL,kPkPlaster);
    PkBox(origin,c,s,0,3.12f,3.0f,totalW+0.48f,0.22f,0.30f,VK_TEX_PLANK,kPkWoodTexDark);
    for (int i = 0; i <= n; ++i) {
        const float x = i*bayW-totalW*0.5f;
        PkPartyWall(origin,c,s,x);
        PkBox(origin,c,s,x,0.26f,3.0f,0.42f,0.42f,0.42f,VK_TEX_STONE,kPkGraniteDark);
        PkPost(origin,c,s,(Vector3){x,0.66f,3.0f},(Vector3){x,3.17f,3.0f},0.14f,0.125f,8,kPkWoodDarkSolid);
        PkBox(origin,c,s,x,2.95f,3.0f,0.52f,0.17f,0.42f,VK_TEX_PLANK,kPkWoodTex);
        PkBox(origin,c,s,x,3.34f,3.16f,0.22f,0.15f,2.15f,VK_TEX_PLANK,kPkWoodTexDark);
        for (int sign = -1; sign <= 1; sign += 2) {
            if (i + sign < 0 || i + sign > n) continue;
            PkPost(origin,c,s,(Vector3){x,2.51f,3.0f},(Vector3){x+sign*0.65f,3.14f,3.0f},
                   0.08f,0.08f,8,kPkWoodSolid);
        }
    }
    for (int i = 0; i < n; ++i) {
        const Vector3 o = PkLocalToWorld(origin,c,s,(Vector3){(i+0.5f)*bayW-totalW*0.5f,0,0});
        const unsigned key = seed+i*47u;
        const float h = 5.88f + PkHash01(key)*0.33f;
        const Color sign = (i+seed)&1u ? kPkVermilion : kPkIndigo;
        const Color timber = PkHash01(key+1u) < 0.5f ? kPkWoodTex : kPkWoodTexDark;
        // Recessed shop doors, lintel, and ventilated transom behind the arcade.
        PkBox(o,c,s,0,0.26f,1.84f,3.32f,2.70f,0.14f,VK_TEX_PLANK,kPkWoodTexDark);
        for (int j = -2; j <= 2; ++j) {
            const float x = j*0.63f;
            PkBox(o,c,s,x,0.32f,1.94f,0.56f,1.96f,0.12f,VK_TEX_PLANK,timber);
            PkBox(o,c,s,x,0.51f,2.01f,0.43f,0.57f,0.06f,VK_TEX_LACQUER,sign);
        }
        PkBox(o,c,s,0,2.29f,1.99f,3.47f,0.16f,0.22f,VK_TEX_PLANK,kPkWoodTex);
        for (int j = -7; j <= 7; ++j)
            PkBox(o,c,s,j*0.215f,2.45f,1.95f,0.067f,0.51f,0.12f,VK_TEX_PLANK,kPkWoodTex);
        // Loft shutters stand out from a framed recess behind a timber gallery.
        PkBox(o,c,s,0,3.36f,-0.25f,bayW-0.26f,h-3.36f,5.7f,VK_TEX_WALL,kPkPlaster);
        PkBox(o,c,s,0,4.01f,2.64f,2.32f,1.50f,0.16f,VK_TEX_PLANK,kPkWoodTexDark);
        for (int side = -1; side <= 1; side += 2) {
            PkBox(o,c,s,side*1.34f,3.98f,2.71f,0.55f,1.57f,0.16f,VK_TEX_LACQUER,sign);
            PkBox(o,c,s,side*1.71f,3.89f,2.69f,0.13f,h-3.89f,0.18f,VK_TEX_PLANK,kPkWoodTex);
        }
        for (int j = -4; j <= 4; ++j) {
            PkBox(o,c,s,j*0.225f,4.03f,2.75f,0.064f,1.46f,0.12f,VK_TEX_PLANK,kPkWoodTex);
            PkBox(o,c,s,j*0.39f,3.76f,3.19f,0.08f,0.61f,0.08f,VK_TEX_PLANK,timber);
        }
        PkBox(o,c,s,0,5.48f,2.74f,3.5f,0.15f,0.27f,VK_TEX_PLANK,kPkWoodTex);
        PkBox(o,c,s,0,4.35f,3.19f,4.04f,0.095f,0.14f,VK_TEX_PLANK,kPkWoodTex);
        PkBox(o,c,s,0,3.67f,2.93f,4.0f,0.15f,0.81f,VK_TEX_PLANK,kPkWoodTexDark);
        // The pitched rain canopy meets its neighbour above the arcade posts.
        const Vector3 a = {-2.1f,3.43f,4.23f}, b = {2.1f,3.43f,4.23f};
        const Vector3 e = {2.1f,3.81f,2.56f}, f = {-2.1f,3.81f,2.56f};
        PkPanel(o,c,s,a,b,e,f,VK_TEX_TILE_NOSE,kPkTileDark,0,0);
        PkPanel(o,c,s,b,a,f,e,VK_TEX_PLANK,kPkWoodTexDark,0,0);
        PkBox(o,c,s,0,3.30f,4.21f,4.2f,0.15f,0.12f,VK_TEX_PLANK,kPkWoodTex);
        PkPlaque(o,c,s,3.04f,3.20f,2.25f,1,sign);
        PkLantern(o,c,s,(i&1) ? -1.38f : 1.38f,3.49f,3.96f,0.26f);
        PkShopRoof(o,c,s,h,1.63f+0.31f*PkHash01(key+2u),i&1 ? kPkTileDark : kPkGranite);
    }
}

void PortKit_DrawHatBoiStage(Vector3 origin, float yawDeg, float width, float depth,
                             unsigned int seed)
{
    (void)seed;
    const float w = fmaxf(width, 8.0f);
    const float d = fmaxf(depth, 5.8f);
    const float deckY = 1.05f, postH = 3.85f;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Granite stage plinth & raised timber deck with front steps (+Z)
    PkBox(origin, cosY, sinY, 0.0f, -0.15f, 0.0f, w + 0.8f, deckY + 0.15f, d + 0.8f,
          VK_TEX_STONE, kPkGranite);
    PkBox(origin, cosY, sinY, 0.0f, deckY - 0.10f, 0.0f, w, 0.14f, d, VK_TEX_PLANK, kPkWoodTex);
    for (int s = -1; s <= 1; s += 2) {
        PkBox(origin, cosY, sinY, (float)s * (w * 0.32f), 0.0f, d * 0.5f + 0.62f,
              1.65f, 0.52f, 0.65f, VK_TEX_STONE, kPkGraniteDark);
    }
    // Red-gold backdrop screen, pleated side wing curtains (cánh gà), banner & side rails
    PkBox(origin, cosY, sinY, 0.0f, deckY + 0.04f, -d * 0.34f, w * 0.82f, postH * 0.84f, 0.22f,
          VK_TEX_LACQUER, kPkVermilion);
    PkBox(origin, cosY, sinY, 0.0f, deckY + 1.45f, -d * 0.34f + 0.13f, w * 0.42f, 1.35f, 0.08f,
          VK_TEX_LACQUER, kPkGold);
    PkBox(origin, cosY, sinY, 0.0f, deckY + postH - 0.56f, d * 0.44f + 0.29f, w * 0.56f, 0.52f, 0.14f,
          VK_TEX_LACQUER, kPkIndigo);
    PkBox(origin, cosY, sinY, 0.0f, deckY + postH - 0.38f, d * 0.44f + 0.38f, w * 0.48f, 0.18f, 0.08f,
          VK_TEX_LACQUER, kPkGold);
    for (int s = -1; s <= 1; s += 2) {
        PkBox(origin, cosY, sinY, (float)s * (w * 0.40f), deckY + 0.04f, -d * 0.08f,
              0.14f, postH * 0.82f, d * 0.44f, VK_TEX_LACQUER, kPkVermilion);
        PkBox(origin, cosY, sinY, (float)s * (w * 0.46f), deckY + 0.72f, d * 0.12f,
              0.16f, 0.14f, d * 0.62f, VK_TEX_PLANK, kPkWoodTexDark);
        PkBox(origin, cosY, sinY, (float)s * (w * 0.46f), deckY + 0.38f, d * 0.12f,
              0.14f, 0.12f, d * 0.62f, VK_TEX_PLANK, kPkWoodTexDark);
    }
    // Lacquered corner pillars + hanging lanterns
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            const float px = (float)sx * (w * 0.46f), pz = (float)sz * (d * 0.44f);
            PkPost(origin, cosY, sinY, (Vector3){px, deckY, pz}, (Vector3){px, deckY + postH, pz},
                   0.18f, 0.16f, 8, kPkVermilion);
        }
        PkBox(origin,cosY,sinY,0,deckY+postH-0.25f,sx*d*0.44f,w+0.25f,0.36f,0.46f,VK_TEX_PLANK,kPkWoodTex);
        PkBox(origin,cosY,sinY,sx*w*0.46f,deckY+postH-0.36f,0,0.33f,0.35f,d+0.72f,VK_TEX_PLANK,kPkWoodTexDark);
        PkLantern(origin,cosY,sinY,sx*w*0.36f,deckY+postH-0.23f,d*0.44f,0.31f);
        for (int j = 0; j <= 5; ++j) {
            PkBox(origin,cosY,sinY,sx*w*0.46f,deckY+0.04f,d*(-0.19f+j*0.104f),
                  0.095f,0.71f,0.095f,VK_TEX_PLANK,kPkWoodTex);
        }
    }
    PkHippedRoof(origin, cosY, sinY, 0.0f, deckY + postH, 0.0f, w + 2.4f, d + 2.2f, 2.55f, kPkTileDark);
}

// Each leaflet grows from a station on the segmented rachis. Bend both
// edges together so the tips droop independently without gaps at the stem.
static void PkLeaflet(Vector3 center, Vector3 axis, Vector3 reach, float drop, Color color)
{
    Vector3 a = Vector3Subtract(center,axis), b = Vector3Add(center,axis);
    for (int j = 1; j <= 3; ++j) {
        const float t = (float)j/3.0f;
        Vector3 p = Vector3Add(center,Vector3Scale(reach,t));
        p.y -= t*t*drop;
        const Vector3 half = Vector3Scale(axis,1.0f-0.96f*t*t);
        const Vector3 e = Vector3Add(p,half), f = Vector3Subtract(p,half);
        const Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b,a),Vector3Subtract(f,a)));
        const Vector2 uv = {0};
        PkQuad((Texture2D){0},a,b,e,f,uv,uv,uv,uv,n,color);
        PkQuad((Texture2D){0},b,a,f,e,uv,uv,uv,uv,Vector3Scale(n,-1),color);
        a = f;
        b = e;
    }
}

void PortKit_DrawNipaPalmClump(Vector3 origin, float yawDeg, float scale, unsigned int seed)
{
    const float sc = fmaxf(scale,0.6f);
    const int segments = 12;
    for (int i = 0; i < 13; ++i) {
        const unsigned k = seed + i*173u;
        const float angle = yawDeg*DEG2RAD + i*2.39996f + 0.28f*PkHash01(k);
        const float c = cosf(angle), s = sinf(angle);
        const float lean = (i+PkHash01(k+1u))/13.0f;
        const float len = (0.85f+lean*2.72f)*sc;
        const float peak = (4.10f-lean*1.8f+0.56f*PkHash01(k+2u))*sc;
        const float bend = (0.31f+lean*0.54f)*peak;
        const float sweep = (PkHash01(k+3u)-0.5f)*sc;
        Vector3 a = {origin.x+c*0.14f*sc,origin.y-0.24f,origin.z+s*0.14f*sc};
        for (int j = 1; j <= segments; ++j) {
            const float t = (float)j/segments;
            const float reach = 0.14f*sc+len*t*(0.38f+0.62f*t);
            const float dy = peak*t*(1.88f-0.88f*t)-bend*t*t*t*t;
            const float side = sweep*t*t;
            const Vector3 b = {origin.x+c*reach-s*side,origin.y+dy,origin.z+s*reach+c*side};
            const float r = Lerp(0.062f,0.008f,t)*sc;
            VillageBake_EmitCylinderEx(a,b,r+0.0045f*sc,r,6,PkTint(kPkFrondDark));
            if (j >= 3) {
                const Vector3 delta = Vector3Subtract(b,a);
                for (int sign = -1; sign <= 1; sign += 2) {
                    for (int m = 0; m < 2; ++m) {
                        const unsigned h = k+j*11u+sign*3+m;
                        const float u = 0.25f+0.50f*m+0.072f*sign;
                        const Vector3 root = Vector3Add(a,Vector3Scale(delta,u));
                        const float length = (0.20f+0.44f*sinf(t*PI))*(0.86f+0.27f*PkHash01(h))*sc;
                        const float forward = 0.28f+0.68f*t;
                        const Vector3 blade = {length*(c*forward-s*sign), length*(0.42f-0.48f*t),
                                               length*(s*forward+c*sign)};
                        const Vector3 axis = Vector3Scale(Vector3Normalize(delta),sc*0.056f);
                        const Color leaf = PkHash01(h+5u) < 0.36f ? kPkFrondBright : kPkFrondDark;
                        PkLeaflet(root,axis,blade,length*(0.41f+0.55f*PkHash01(h+2u)),leaf);
                    }
                }
            }
            a = b;
        }
    }
}

void PortKit_DrawWaterShrine(Vector3 origin, float yawDeg, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Granite riverside plinth & front entry gateposts
    PkBox(origin, cosY, sinY, 0.0f, -0.25f, 0.0f, 8.6f, 0.72f, 9.2f, VK_TEX_STONE, kPkGranite);
    for (int s = -1; s <= 1; s += 2) {
        const float px = (float)s * 2.15f;
        PkBox(origin, cosY, sinY, px, 0.45f, 3.8f, 0.78f, 2.85f, 0.78f, VK_TEX_LATERITE, kPkLaterite);
        PkBox(origin, cosY, sinY, px, 3.30f, 3.8f, 0.96f, 0.26f, 0.96f, VK_TEX_STONE, kPkGranite);
        VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){px, 3.75f, 3.8f}),
                                 0.20f, 6, 8, PkTint(kPkLanternGlow));
    }
    // Tiered bronze tripod incense censer (lư hương) on carved granite plinth
    PkBox(origin, cosY, sinY, 0.0f, 0.47f, 1.85f, 1.24f, 0.24f, 1.24f, VK_TEX_STONE, kPkGraniteDark);
    for (int leg = 0; leg < 3; ++leg) {
        const float la = (float)leg * (2.0f * PI / 3.0f) + 0.52f;
        const float lx = cosf(la) * 0.34f, lz = sinf(la) * 0.34f;
        PkPost(origin, cosY, sinY, (Vector3){lx, 0.71f, 1.85f + lz},
               (Vector3){lx * 0.78f, 1.12f, 1.85f + lz * 0.78f}, 0.08f, 0.07f, 6, kPkBronzeDark);
    }
    VillageBake_EmitCylinder(PkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.06f, 1.85f}),
                             0.34f, 0.48f, 0.42f, 10, PkTint(kPkBronzeDark));
    VillageBake_EmitCylinder(PkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.46f, 1.85f}),
                             0.52f, 0.50f, 0.12f, 10, PkTint(kPkBronzeRim));
    VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.56f, 1.85f}),
                             0.12f, 5, 6, PkTint(kPkLanternGlow));
    // Compact open-front shrine hall (red-lacquer posts + dark-tile hipped roof)
    PkBox(origin, cosY, sinY, 0.0f, 0.47f, -1.8f, 6.2f, 3.05f, 3.8f, VK_TEX_WALL, kPkPlaster);
    PkBox(origin, cosY, sinY, 0.0f, 0.47f, 0.12f, 2.2f, 2.25f, 0.14f, VK_TEX_LACQUER, kPkVermilion);
    for (int s = -1; s <= 1; s += 2) {
        PkPost(origin, cosY, sinY, (Vector3){(float)s * 2.75f, 0.47f, 0.62f},
               (Vector3){(float)s * 2.75f, 3.52f, 0.62f}, 0.15f, 0.14f, 8, kPkVermilion);
    }
    PkBox(origin,cosY,sinY,0,3.29f,0.62f,6.94f,0.38f,0.41f,VK_TEX_PLANK,kPkWoodTexDark);
    PkPlaque(origin,cosY,sinY,3.11f,0.86f,2.14f,1,kPkIndigo);
    for (int side = -1; side <= 1; side += 2) {
        PkBox(origin,cosY,sinY,side*2.75f,0.47f,0.62f,0.46f,0.33f,0.46f,VK_TEX_STONE,kPkGraniteDark);
        PkBox(origin,cosY,sinY,side*2.75f,3.08f,0.62f,0.65f,0.22f,0.57f,VK_TEX_PLANK,kPkWoodTex);
        PkLantern(origin,cosY,sinY,side*1.86f,3.28f,0.73f,0.23f);
        PkBox(origin,cosY,sinY,side*1.2f,0.47f,0.20f,0.18f,2.46f,0.18f,VK_TEX_PLANK,kPkWoodTexDark);
        PkBox(origin,cosY,sinY,side*0.51f,1.56f,0.21f,0.87f,0.99f,0.11f,VK_TEX_PLANK,kPkWoodTexDark);
        for (int j = -2; j <= 2; ++j)
            PkBox(origin,cosY,sinY,side*0.51f+j*0.157f,1.57f,0.28f,0.051f,0.97f,0.067f,VK_TEX_PLANK,kPkWoodTex);
    }
    PkHippedRoof(origin, cosY, sinY, 0.0f, 3.52f, -1.25f, 8.2f, 6.4f, 2.25f, kPkTileDark);
}
