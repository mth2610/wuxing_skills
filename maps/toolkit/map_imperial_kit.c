// maps/toolkit/map_imperial_kit.c
// Reusable Vietnamese Imperial Architecture Toolkit (Hậu Lê / Lam Kinh style).

#include "maps/toolkit/map_imperial_kit.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>

static VillageKitContext s_impCtx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.5f, -0.7f, -0.4f},
    .directLight = 1.0f,
};

// Active architectural style palette (IMP_STYLE_HAU_LE default; IMP_STYLE_BRONZE_AGE for Metal-era citadels).
static ImperialStyle s_impStyle = IMP_STYLE_HAU_LE;
static Color kImpBlueStone     = {134, 138, 130, 255};
static Color kImpBlueStoneHi   = {164, 166, 156, 255};
static Color kImpBlueStoneDark = {98, 104, 96, 255};
static Color kImpLimWood       = {82, 54, 38, 255};
static Color kImpLimWoodLight  = {122, 86, 58, 255};
static Color kImpVermilion     = {152, 44, 34, 255};
static Color kImpGold          = {208, 166, 68, 255};
static Color kImpBrick         = {148, 86, 62, 255};
static Color kImpBrickDark     = {114, 66, 48, 255};
static Color kImpTile          = {206, 186, 168, 255};
static Color kImpRidge         = {92, 82, 74, 255};
static Color kImpTurf          = {96, 120, 74, 255};
static Color kImpShaftWarm     = {171, 59, 42, 255};
static Color kImpShaftPlain    = {114, 74, 47, 255};
static Color kImpSlopeHi       = {223, 222, 215, 255};
static Color kImpSlopeAlt      = {191, 206, 205, 255};
static Color kImpCorridorSlope = {219, 214, 199, 255};
static Color kImpPlaque        = {44, 62, 102, 255};

void ImperialKit_SetStyle(ImperialStyle style)
{
    s_impStyle = style;
    if (style == IMP_STYLE_BRONZE_AGE) {
        // Cool mineral slate-granite, charred weathered ironwood, charcoal-slate tile, aged Đông Sơn bronze.
        kImpBlueStone     = (Color){118, 124, 128, 255};
        kImpBlueStoneHi   = (Color){152, 158, 162, 255};
        kImpBlueStoneDark = (Color){82, 88, 92, 255};
        kImpLimWood       = (Color){56, 48, 42, 255};
        kImpLimWoodLight  = (Color){92, 78, 66, 255};
        kImpVermilion     = (Color){74, 60, 48, 255};    // dark bronze-umber replacing Hậu Lê red lacquer
        kImpGold          = (Color){174, 146, 86, 255};  // aged cast bronze replacing bright gold leaf
        kImpBrick         = (Color){126, 114, 100, 255};
        kImpBrickDark     = (Color){94, 86, 76, 255};
        kImpTile          = (Color){128, 134, 138, 255};
        kImpRidge         = (Color){62, 66, 70, 255};
        kImpTurf          = (Color){126, 120, 86, 255};
        kImpShaftWarm     = (Color){74, 58, 48, 255};
        kImpShaftPlain    = (Color){62, 52, 44, 255};
        kImpSlopeHi       = (Color){142, 148, 152, 255};
        kImpSlopeAlt      = (Color){126, 134, 138, 255};
        kImpCorridorSlope = (Color){146, 150, 152, 255};
        kImpPlaque        = (Color){52, 62, 64, 255};    // oxidized dark bronze-verdigris plaque
    } else {
        kImpBlueStone     = (Color){134, 138, 130, 255};
        kImpBlueStoneHi   = (Color){164, 166, 156, 255};
        kImpBlueStoneDark = (Color){98, 104, 96, 255};
        kImpLimWood       = (Color){82, 54, 38, 255};
        kImpLimWoodLight  = (Color){122, 86, 58, 255};
        kImpVermilion     = (Color){152, 44, 34, 255};
        kImpGold          = (Color){208, 166, 68, 255};
        kImpBrick         = (Color){148, 86, 62, 255};
        kImpBrickDark     = (Color){114, 66, 48, 255};
        kImpTile          = (Color){206, 186, 168, 255};
        kImpRidge         = (Color){92, 82, 74, 255};
        kImpTurf          = (Color){96, 120, 74, 255};
        kImpShaftWarm     = (Color){171, 59, 42, 255};
        kImpShaftPlain    = (Color){114, 74, 47, 255};
        kImpSlopeHi       = (Color){223, 222, 215, 255};
        kImpSlopeAlt      = (Color){191, 206, 205, 255};
        kImpCorridorSlope = (Color){219, 214, 199, 255};
        kImpPlaque        = (Color){44, 62, 102, 255};
    }
}

ImperialStyle ImperialKit_GetStyle(void)
{
    return s_impStyle;
}

void ImperialKit_SetContext(const VillageKitContext *ctx)
{
    if (ctx) s_impCtx = *ctx;
}

static inline Color ImpTint(Color c)
{
    return ColorTint(c, s_impCtx.propTint);
}

static inline Vector3 ImpLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 p)
{
    return (Vector3){
        origin.x + p.x * cosY + p.z * sinY,
        origin.y + p.y,
        origin.z - p.x * sinY + p.z * cosY
    };
}

static inline Vector3 ImpRotDir(float cosY, float sinY, Vector3 n)
{
    return (Vector3){n.x * cosY + n.z * sinY, n.y, -n.x * sinY + n.z * cosY};
}

static void ImpQuad(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                    Vector2 uva, Vector2 uvb, Vector2 uvc, Vector2 uvd,
                    Vector3 normal, Color baseColor)
{
    const Color col = VillageKit_FaceTint(ImpTint(baseColor), normal);
    VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
}

// Oriented textured box in local space (center x, bottom y, center z; width w, height h, depth d).
static void ImpBox(Vector3 origin, float cosY, float sinY,
                   float x, float y, float z, float w, float h, float d,
                   VillageKitTexId texId, Color color)
{
    const Texture2D tex = s_impCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(texId);
    const float inv = tex.id ? (1.0f / fmaxf(VillageKit_GetArchTexMeters(texId), 0.25f)) : 1.0f;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const Vector3 p000 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z - hd});
    const Vector3 p100 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z - hd});
    const Vector3 p101 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z + hd});
    const Vector3 p001 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z + hd});
    const Vector3 p010 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z - hd});
    const Vector3 p110 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z - hd});
    const Vector3 p111 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z + hd});
    const Vector3 p011 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z + hd});

    const float uW = w * inv, uD = d * inv, uH = h * inv;
    // +Z front
    ImpQuad(tex, p001, p101, p111, p011, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){0,0,1}), color);
    // -Z back
    ImpQuad(tex, p100, p000, p010, p110, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){0,0,-1}), color);
    // +X right
    ImpQuad(tex, p101, p100, p110, p111, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){1,0,0}), color);
    // -X left
    ImpQuad(tex, p000, p001, p011, p010, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){-1,0,0}), color);
    // +Y top
    ImpQuad(tex, p011, p111, p110, p010, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uD}, (Vector2){0,uD},
            (Vector3){0,1,0}, color);
}

static void ImpPost(Vector3 origin, float cosY, float sinY,
                    Vector3 a, Vector3 b, float rBot, float rTop, Color color)
{
    const Vector3 wa = ImpLocalToWorld(origin, cosY, sinY, a);
    const Vector3 wb = ImpLocalToWorld(origin, cosY, sinY, b);
    VillageBake_EmitCylinderEx(wa, wb, rBot, rTop, 10, ImpTint(color));
}

// ============================================================================
// 1. Low-Level Imperial Architectural Elements
// ============================================================================

void ImperialKit_DrawLotusColumn(Vector3 basePos, float height, float radius, bool vermilion)
{
    const float r = fmaxf(radius, 0.14f);
    // Square Thanh Hóa bluestone plinth (đế vuông đá xanh)
    ImpBox(basePos, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, r * 3.1f, 0.18f, r * 3.1f, VK_TEX_STONE, kImpBlueStone);
    // Carved lotus-petal pedestal (chân tảng chạm cánh sen)
    VillageBake_EmitCylinder((Vector3){basePos.x, basePos.y + 0.18f, basePos.z},
                             r * 1.16f, r * 1.48f, 0.22f, 12, ImpTint(kImpBlueStoneHi));
    VillageBake_EmitCylinder((Vector3){basePos.x, basePos.y + 0.40f, basePos.z},
                             r * 1.04f, r * 1.14f, 0.08f, 12, ImpTint(kImpBlueStoneDark));
    // Tapered ironwood column (cột lim)
    const Color shaftCol = vermilion ? kImpShaftWarm : kImpShaftPlain;
    VillageKit_DrawLacquerPost((Vector3){basePos.x,basePos.y+0.46f,basePos.z},
                               height-0.64f,r,shaftCol);
    VillageBake_EmitCylinder((Vector3){basePos.x,basePos.y+0.48f,basePos.z},
                             r*1.02f,r*1.04f,0.083f,14,ImpTint(kImpLimWood));
    // Decorative brass/gold collar band near top & carved wooden capital (đấu)
    VillageBake_EmitCylinder((Vector3){basePos.x, basePos.y + height - 0.34f, basePos.z},
                             r * 0.94f, r * 0.94f, 0.08f, 12, ImpTint(kImpGold));
    ImpBox(basePos, 1.0f, 0.0f, 0.0f, height - 0.20f, 0.0f, r * 2.4f, 0.20f, r * 2.4f, VK_TEX_PLANK, kImpLimWood);
}

void ImperialKit_DrawLatticeDoorBay(Vector3 center, float yawDeg, float width, float height, bool openLeaves)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    if (!(width > 0.2f && height > 0.44f)) return;
    const float sillH = 0.22f;
    // Wooden threshold (ngưỡng cửa) & top transom lintel (xà ngưỡng)
    ImpBox(center, cosY, sinY, 0.0f, 0.0f, 0.0f, width, sillH, 0.24f, VK_TEX_LACQUER, kImpLimWood);
    ImpBox(center, cosY, sinY, 0.0f, height - 0.22f, 0.0f, width, 0.22f, 0.24f, VK_TEX_LACQUER, kImpVermilion);

    // 4-leaf folding palace door (cửa bức bàn)
    const int leaves = 4;
    const float leafW = (width - 0.20f) / (float)leaves;
    const float doorH = height - sillH - 0.22f;
    for (int i = 0; i < leaves; ++i) {
        const float lx = -width * 0.5f + 0.10f + ((float)i + 0.5f) * leafW;
        if (openLeaves && (i == 1 || i == 2)) {
            // Central leaves swung inward
            const float side = (i == 1) ? -1.0f : 1.0f;
            const float hx = lx + side * leafW * 0.45f;
            ImpBox(center, cosY, sinY, hx, sillH, -leafW * 0.50f, 0.09f, doorH * 0.52f, leafW * 0.92f,
                   VK_TEX_LACQUER, kImpVermilion);
            ImpBox(center, cosY, sinY, hx, sillH + doorH * 0.52f, -leafW * 0.50f, 0.06f, doorH * 0.46f, leafW * 0.92f,
                   VK_TEX_LACQUER, kImpGold);
        } else {
            // Closed panel: lower solid carved board + upper lattice mullions (song con tiện)
            ImpBox(center, cosY, sinY, lx, sillH, 0.0f, leafW * 0.92f, doorH * 0.50f, 0.08f, VK_TEX_LACQUER, kImpVermilion);
            ImpBox(center, cosY, sinY, lx, sillH + 0.08f, 0.045f, leafW * 0.70f, doorH * 0.34f, 0.03f, VK_TEX_LACQUER, kImpLimWood);
            for (int j = 0; j < 3; ++j)
                ImpBox(center,cosY,sinY,lx,sillH+doorH*(0.60f+0.12f*j),0.036f,
                       leafW*0.94f,0.04f,0.042f,VK_TEX_LACQUER,kImpLimWoodLight);
            // Upper horizontal rails + vertical lattice bars
            ImpBox(center, cosY, sinY, lx, sillH + doorH * 0.50f, 0.0f, leafW * 0.92f, 0.07f, 0.08f, VK_TEX_LACQUER, kImpLimWood);
            ImpBox(center, cosY, sinY, lx, sillH + doorH * 0.94f, 0.0f, leafW * 0.92f, 0.07f, 0.08f, VK_TEX_LACQUER, kImpLimWood);
            for (int b = -1; b <= 1; ++b) {
                const float bx = lx + (float)b * leafW * 0.24f;
                ImpBox(center, cosY, sinY, bx, sillH + doorH * 0.51f, 0.0f, 0.057f, doorH * 0.44f, 0.05f, VK_TEX_LACQUER, kImpGold);
            }
        }
    }
}

// Curved imperial roof tier helper (4 curved hipped slopes with upturned corner eaves / đầu đao)
static void ImpRoofTier(Vector3 origin, float cosY, float sinY,
                        float baseY, float w, float d, float rise, bool goldRidge)
{
    if (!(w > 0 && d > 0 && rise > 0)) return;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const float ridgeHalf = fmaxf(0.25f, (w >= d ? (w - d * 0.72f) : (d - w * 0.72f)) * 0.5f);
    const bool alongX = (w >= d);
    const float cornerLift = fminf(0.75f, 0.22f + 0.035f * fminf(w, d));
    const int segs = 6;

    // 4 corners in local space (CCW from +Z)
    const Vector3 c[4] = {
        {-hw, baseY,  hd}, { hw, baseY,  hd},
        { hw, baseY, -hd}, {-hw, baseY, -hd}
    };
    const Vector3 rA = alongX ? (Vector3){-ridgeHalf, baseY + rise, 0.0f} : (Vector3){0.0f, baseY + rise,  ridgeHalf};
    const Vector3 rB = alongX ? (Vector3){ ridgeHalf, baseY + rise, 0.0f} : (Vector3){0.0f, baseY + rise, -ridgeHalf};
    const Vector3 rStart[4] = {rA, alongX ? rB : rA, rB, alongX ? rA : rB};
    const Vector3 rEnd[4]   = {alongX ? rB : rA, rB, alongX ? rA : rB, rA};

    for (int side = 0; side < 4; ++side) {
        const Vector3 e0 = c[side];
        const Vector3 e1 = c[(side + 1) % 4];
        const Vector3 t0 = rStart[side];
        const Vector3 t1 = rEnd[side];

        VillageKit_DrawTileSlope(ImpLocalToWorld(origin,cosY,sinY,e0), ImpLocalToWorld(origin,cosY,sinY,e1),
                                 ImpLocalToWorld(origin,cosY,sinY,t0), ImpLocalToWorld(origin,cosY,sinY,t1),
                                 cornerLift,0.60f,0.17f,goldRidge ? kImpSlopeHi :
                                 kImpSlopeAlt,kImpVermilion);

        // Curved hip ridge (bờ chảy) & upturned dragon-tail corner finial (đầu đao)
        Vector3 prev = e0;
        prev.y += cornerLift;
        for (int s = 1; s <= segs; ++s) {
            const float v = (float)s / (float)segs;
            Vector3 cur = Vector3Lerp(e0, t0, v);
            cur.y += rise * 0.60f * (v*v-v) + (1.0f - v) * (1.0f - v) * cornerLift;
            ImpPost(origin, cosY, sinY, prev, cur, 0.10f, 0.09f, kImpRidge);
            prev = cur;
        }
        // Đầu đao upturned curl at corner
        const Vector3 tipBase = {e0.x, e0.y + cornerLift, e0.z};
        const Vector3 outDir = Vector3Normalize((Vector3){e0.x, 0.0f, e0.z});
        const Vector3 tipMid = {tipBase.x + outDir.x * 0.42f, tipBase.y + 0.28f, tipBase.z + outDir.z * 0.42f};
        const Vector3 tipEnd = {tipMid.x + outDir.x * 0.18f, tipMid.y + 0.40f, tipMid.z + outDir.z * 0.18f};
        ImpPost(origin, cosY, sinY, tipBase, tipMid, 0.11f, 0.075f, goldRidge ? kImpGold : kImpRidge);
        ImpPost(origin, cosY, sinY, tipMid, tipEnd, 0.075f, 0.035f, goldRidge ? kImpGold : kImpRidge);

        // Exposed rafter tails (đầu rui) under the eave
        const int rafters = (int)Clamp(ceilf(Vector3Distance(e0, e1) / 1.15f), 2.0f, 28.0f);
        for (int r = 1; r < rafters; ++r) {
            const float u = (float)r / (float)rafters;
            Vector3 pt = Vector3Lerp(e0, e1, u);
            pt.y += powf(fabsf(2.0f * u - 1.0f), 4.0f) * cornerLift - 0.16f;
            Vector3 inPt = Vector3Lerp(pt, Vector3Lerp(t0, t1, u), 0.16f);
            inPt.y = pt.y + 0.06f;
            inPt.y += 0.077f * rise;
            ImpPost(origin, cosY, sinY, pt, inPt, 0.055f, 0.055f, kImpLimWoodLight);
        }
    }

    // Ornate main ridge (bờ nóc) + end finials (kìm nóc) + central flaming pearl (mặt nhật)
    ImpPost(origin, cosY, sinY, rA, rB, 0.15f, 0.15f, kImpRidge);
    ImpPost(origin, cosY, sinY, (Vector3){rA.x, rA.y + 0.14f, rA.z}, (Vector3){rB.x, rB.y + 0.14f, rB.z},
            0.09f, 0.09f, goldRidge ? kImpGold : kImpRidge);
    const Vector3 rMid = Vector3Lerp(rA, rB, 0.5f);
    if (goldRidge) {
        VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){rMid.x, rMid.y + 0.42f, rMid.z}),
                                 0.26f, 6, 8, ImpTint(kImpGold));
        // Flanking dragon crests along the ridge (lưỡng long chầu nguyệt)
        const Vector3 rDir = Vector3Normalize(Vector3Subtract(rB, rA));
        for (int s = -1; s <= 1; s += 2) {
            const Vector3 d0 = Vector3Add(rMid, Vector3Scale(rDir, (float)s * 0.45f));
            const Vector3 d1 = Vector3Add(rMid, Vector3Scale(rDir, (float)s * 1.45f));
            ImpPost(origin, cosY, sinY, (Vector3){d0.x, d0.y + 0.34f, d0.z},
                    (Vector3){d1.x, d1.y + 0.18f, d1.z}, 0.11f, 0.07f, kImpGold);
        }
    }
    // Curled ceramic ridge ends with an inner return and swept crest.
    const Vector3 axis = Vector3Normalize(Vector3Subtract(rB,rA));
    for (int side = -1; side <= 1; side += 2) {
        Vector3 last = side > 0 ? rB : rA;
        const Vector3 root = last;
        for (int i = 1; i <= 6; ++i) {
            const float t = i/6.0f;
            Vector3 p = Vector3Add(root,Vector3Scale(axis,side*(0.62f*sinf(PI*t)-0.12f*t)));
            p.y += 0.94f*t;
            ImpPost(origin,cosY,sinY,last,p,0.19f-0.13f*t,0.17f-0.13f*t,
                    i >= 5 && goldRidge ? kImpGold : kImpRidge);
            last = p;
        }
    }
    // Kìm nóc (upturned ridge-end finials)
    ImpPost(origin, cosY, sinY, rA, (Vector3){rA.x, rA.y + 0.55f, rA.z}, 0.14f, 0.07f, goldRidge ? kImpGold : kImpRidge);
    ImpPost(origin, cosY, sinY, rB, (Vector3){rB.x, rB.y + 0.55f, rB.z}, 0.14f, 0.07f, goldRidge ? kImpGold : kImpRidge);
}

void ImperialKit_DrawImperialRoof(Vector3 center, float yawDeg, float width, float depth,
                                  float rise, bool doubleTier, bool goldRidge)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    if (!doubleTier) {
        ImpRoofTier(center, cosY, sinY, 0.0f, width, depth, rise, goldRidge);
        return;
    }
    // Lower sweeping tier
    ImpRoofTier(center, cosY, sinY, 0.0f, width, depth, rise * 0.58f, false);
    // Clerestory neck (cổ diêm) with vermilion frieze & gold lattice panels
    const float cw = width * 0.68f, cd = depth * 0.64f;
    const float cy = rise * 0.055f, ch = rise * 0.70f;
    ImpBox(center, cosY, sinY, 0.0f, cy, 0.0f, cw, ch, cd, VK_TEX_PLANK, kImpVermilion);
    ImpBox(center, cosY, sinY, 0.0f, cy + ch * 0.78f, 0.0f, cw + 0.08f, 0.10f, cd + 0.08f, VK_TEX_PLANK, kImpGold);
    for (int side = -1; side <= 1; side += 2) {
        for (int i = -5; i <= 5; ++i)
            ImpBox(center,cosY,sinY,i*cw*0.096f,cy+ch*0.17f,side*cd*0.5f,0.14f,ch*0.60f,0.16f,
                   VK_TEX_PLANK,kImpLimWoodLight);
    }
    // Upper tier (chồng diêm) clears the clerestory frieze cleanly with zero overlap.
    ImpRoofTier(center, cosY, sinY, cy + ch * 0.96f, width * 0.78f, depth * 0.74f, rise * 0.58f, goldRidge);
}

void ImperialKit_DrawDragonStairs(Vector3 bottomCenter, float yawDeg, float width,
                                  float rise, float run, int steps)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int n = steps > 2 ? steps : 5;
    const float stepH = rise / (float)n;
    const float stepD = run / (float)n;

    // Stepped Thanh Hóa bluestone treads (ascending along -Z in local space)
    for (int i = 0; i < n; ++i) {
        const float y = (float)i * stepH;
        const float z = -((float)i + 0.5f) * stepD;
        ImpBox(bottomCenter, cosY, sinY, 0.0f, -0.01f, z, width, y + stepH + 0.01f, stepD,
               VK_TEX_STONE, (i % 2 == 0) ? kImpBlueStone : kImpBlueStoneHi);
    }

    // Two sculpted undulating stone dragon balustrades (thành bậc rồng đá uốn lượn)
    for (int side = -1; side <= 1; side += 2) {
        const float bx = (float)side * (width * 0.5f + 0.34f);
        // Sloped stone cheek-wall beneath the dragon body
        for (int i = 0; i < n; ++i) {
            const float y = (float)i * stepH;
            const float z = -((float)i + 0.5f) * stepD;
            ImpBox(bottomCenter, cosY, sinY, bx, 0.0f, z, 0.54f, y + 0.58f, stepD + 0.06f,
                   VK_TEX_STONE, kImpBlueStone);
        }
        // Raised spine, dorsal crest and the narrowing tail follow the rake.
        const int segs = 14;
        Vector3 prev = {bx, 0.68f, 0.15f};
        for (int s = 1; s <= segs; ++s) {
            const float t = (float)s / (float)segs;
            const float wave = 0.14f * sinf(t * PI * 3.0f);
            Vector3 cur = {bx, 0.68f + t * rise + wave, 0.15f - t * (run + 0.25f)};
            const float r = 0.225f - 0.09f*t;
            ImpPost(bottomCenter,cosY,sinY,prev,cur,r+0.007f,r,kImpBlueStone);
            const Vector3 fin = {bx,cur.y+r+0.115f*(1-t),cur.z-0.10f};
            ImpPost(bottomCenter,cosY,sinY,cur,fin,0.105f,0.022f,kImpBlueStoneHi);
            if (s%2 == 0) {
                const Vector3 curl = {bx+side*0.251f,cur.y-0.30f,cur.z};
                VillageBake_EmitSphereEx(ImpLocalToWorld(bottomCenter,cosY,sinY,curl),
                                         0.104f,4,7,ImpTint(kImpBlueStoneHi));
                ImpPost(bottomCenter,cosY,sinY,curl,
                        (Vector3){curl.x,curl.y+0.125f,curl.z-0.23f},0.078f,0.024f,kImpBlueStoneHi);
            }
            prev = cur;
        }
        // Raised sculpted dragon head (đầu rồng chầu) + snout + mane crest at bottom
        const Vector3 headPos = ImpLocalToWorld(bottomCenter, cosY, sinY, (Vector3){bx, 0.86f, 0.34f});
        const Vector3 snoutPos = ImpLocalToWorld(bottomCenter, cosY, sinY, (Vector3){bx, 0.74f, 0.66f});
        const Vector3 crestPos = ImpLocalToWorld(bottomCenter, cosY, sinY, (Vector3){bx, 1.18f, 0.16f});
        VillageBake_EmitSphereEx(headPos,0.314f,9,12,ImpTint(kImpBlueStone));
        // Separate lower jaw, paired brows, nostrils and swept-back horns.
        ImpPost(bottomCenter,cosY,sinY,(Vector3){bx,0.66f,0.31f},
                (Vector3){bx,0.55f,0.69f},0.19f,0.105f,kImpBlueStoneDark);
        for (int flank = -1; flank <= 1; flank += 2) {
            const Vector3 eye = {bx+flank*0.225f,0.934f,0.54f};
            VillageBake_EmitSphereEx(ImpLocalToWorld(bottomCenter,cosY,sinY,eye),
                                     0.061f,5,8,ImpTint(kImpBlueStoneDark));
            ImpPost(bottomCenter,cosY,sinY,(Vector3){bx+flank*0.11f,0.96f,0.59f},
                    (Vector3){bx+flank*0.36f,1.08f,0.35f},0.071f,0.043f,kImpBlueStoneHi);
            ImpPost(bottomCenter,cosY,sinY,(Vector3){bx+flank*0.16f,1.0f,0.30f},
                    (Vector3){bx+flank*0.27f,1.36f,-0.06f},0.094f,0.021f,kImpBlueStoneHi);
            ImpPost(bottomCenter,cosY,sinY,(Vector3){bx+flank*0.09f,0.82f,0.64f},
                    (Vector3){bx+flank*0.095f,0.85f,0.71f},0.053f,0.042f,kImpBlueStoneDark);
            for (int i = 0; i < 3; ++i) {
                const float y = 0.69f+0.127f*i;
                ImpPost(bottomCenter,cosY,sinY,(Vector3){bx+flank*0.24f,y,0.35f},
                        (Vector3){bx+flank*0.36f,y+0.17f,-0.02f},0.096f,0.025f,kImpBlueStoneHi);
            }
        }
        VillageBake_EmitCylinderEx(headPos, snoutPos, 0.22f, 0.15f, 8, ImpTint(kImpBlueStoneHi));
        VillageBake_EmitCylinderEx(headPos, crestPos, 0.18f, 0.07f, 8, ImpTint(kImpBlueStone));
    }
}

void ImperialKit_DrawStoneGuardian(Vector3 origin, float yawDeg, ImperialStatueKind kind)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Carved stepped stone pedestal (bệ đá)
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, 0.0f, 1.18f, 0.26f, 1.48f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, cosY, sinY, 0.0f, 0.26f, 0.0f, 0.96f, 0.22f, 1.24f, VK_TEX_STONE, kImpBlueStone);
    const float y = 0.48f;

    switch (kind) {
        case IMP_STATUE_NGHE: {
            // Curled mane framing the face, ears, brow, nose and forepaws.
            for (int i = 0; i < 11; ++i) {
                const float a = -0.45f+i*0.40f;
                const Vector3 curl = {0.255f*cosf(a),y+0.87f+0.245f*sinf(a),0.15f};
                VillageBake_EmitSphereEx(ImpLocalToWorld(origin,cosY,sinY,curl),
                                         0.112f,5,7,ImpTint(kImpBlueStone));
            }
            for (int side = -1; side <= 1; side += 2) {
                ImpPost(origin,cosY,sinY,(Vector3){side*0.17f,y+1.0f,0.18f},
                        (Vector3){side*0.26f,y+1.21f,0.16f},0.11f,0.026f,kImpBlueStoneHi);
                ImpPost(origin,cosY,sinY,(Vector3){side*0.04f,y+0.95f,0.425f},
                        (Vector3){side*0.22f,y+1.05f,0.32f},0.056f,0.03f,kImpBlueStoneHi);
                VillageBake_EmitSphereEx(ImpLocalToWorld(origin,cosY,sinY,
                    (Vector3){side*0.116f,y+0.92f,0.394f}),0.045f,5,7,ImpTint(kImpBlueStoneDark));
                VillageBake_EmitSphereEx(ImpLocalToWorld(origin,cosY,sinY,
                    (Vector3){side*0.18f,y+0.075f,0.32f}),0.13f,5,7,ImpTint(kImpBlueStoneHi));
            }
            ImpPost(origin,cosY,sinY,(Vector3){0,y+0.83f,0.43f},(Vector3){0,y+0.85f,0.50f},
                    0.079f,0.066f,kImpBlueStoneDark);
            // Seated body and upright chest.
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.28f, -0.18f}), 0.32f, 7, 8, ImpTint(kImpBlueStone));
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.22f, -0.12f}, (Vector3){0.0f, y + 0.72f, 0.14f}, 0.28f, 0.24f, kImpBlueStoneHi);
            ImpPost(origin, cosY, sinY, (Vector3){-0.18f, y, 0.24f}, (Vector3){-0.16f, y + 0.56f, 0.18f}, 0.09f, 0.08f, kImpBlueStone);
            ImpPost(origin, cosY, sinY, (Vector3){ 0.18f, y, 0.24f}, (Vector3){ 0.16f, y + 0.56f, 0.18f}, 0.09f, 0.08f, kImpBlueStone);
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.88f, 0.20f}), 0.24f, 7, 8, ImpTint(kImpBlueStoneHi));
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.84f, 0.24f}, (Vector3){0.0f, y + 0.80f, 0.44f}, 0.14f, 0.10f, kImpBlueStoneHi);
            break;
        }
        case IMP_STATUE_MANDARIN: {
            // Standing court mandarin (Quan hầu đá): robe, clasped sleeves, head, court hat (mũ cánh chuồn)
            VillageBake_EmitCylinder(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y, 0.0f}),
                                     0.26f, 0.34f, 1.12f, 10, ImpTint(kImpBlueStone));
            ImpBox(origin, cosY, sinY, 0.0f, y + 0.72f, 0.12f, 0.54f, 0.34f, 0.26f, VK_TEX_STONE, kImpBlueStoneHi);
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 1.28f, 0.02f}), 0.18f, 7, 8, ImpTint(kImpBlueStoneHi));
            ImpBox(origin, cosY, sinY, 0.0f, y + 1.42f, 0.0f, 0.42f, 0.14f, 0.24f, VK_TEX_STONE, kImpBlueStoneDark);
            break;
        }
        case IMP_STATUE_ELEPHANT: {
            // Imperial stone elephant (Voi đá): broad barrel body, 4 pillar legs, head & curved trunk
            ImpBox(origin, cosY, sinY, 0.0f, y + 0.32f, -0.05f, 0.68f, 0.56f, 0.96f, VK_TEX_STONE, kImpBlueStone);
            for (int ix = -1; ix <= 1; ix += 2)
                for (int iz = -1; iz <= 1; iz += 2)
                    ImpPost(origin, cosY, sinY, (Vector3){ix * 0.22f, y, iz * 0.32f},
                            (Vector3){ix * 0.22f, y + 0.40f, iz * 0.32f}, 0.13f, 0.12f, kImpBlueStoneDark);
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.68f, 0.46f}), 0.28f, 7, 8, ImpTint(kImpBlueStoneHi));
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.58f, 0.64f}, (Vector3){0.0f, y + 0.12f, 0.68f}, 0.11f, 0.06f, kImpBlueStoneHi);
            break;
        }
        case IMP_STATUE_HORSE:
        case IMP_STATUE_TIGER:
        default: {
            // Saddled warhorse / guardian tiger on pedestal
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.56f, -0.34f}, (Vector3){0.0f, y + 0.56f, 0.32f}, 0.24f, 0.24f, kImpBlueStone);
            for (int ix = -1; ix <= 1; ix += 2)
                for (int iz = -1; iz <= 1; iz += 2)
                    ImpPost(origin, cosY, sinY, (Vector3){ix * 0.16f, y, iz * 0.28f},
                            (Vector3){ix * 0.16f, y + 0.52f, iz * 0.28f}, 0.075f, 0.07f, kImpBlueStoneDark);
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.62f, 0.26f}, (Vector3){0.0f, y + 0.96f, 0.44f}, 0.15f, 0.12f, kImpBlueStoneHi);
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.96f, 0.44f}, (Vector3){0.0f, y + 0.84f, 0.64f}, 0.11f, 0.08f, kImpBlueStoneHi);
            break;
        }
    }
}

void ImperialKit_DrawStoneEmbankment(Vector3 a, Vector3 b, float topY, float bottomY)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.25f) return;
    const Vector3 mid = {0.5f * (a.x + b.x), bottomY, 0.5f * (a.z + b.z)};
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float h = fmaxf(0.4f, topY - bottomY);
    ImpBox(mid, cosY, sinY, 0.0f, 0.0f, 0.0f, len, h, 1.15f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(mid, cosY, sinY, 0.0f, h - 0.20f, 0.0f, len + 0.12f, 0.24f, 1.38f, VK_TEX_STONE, kImpBlueStoneHi);
}

void ImperialKit_DrawBronzeTripod(Vector3 origin)
{
    // Ceremonial imperial incense cauldron (Đỉnh đồng / Lư hương lớn) on carved bluestone dais
    const Color bronze = {74, 82, 68, 255};
    const Color bronzeHi = {112, 118, 94, 255};
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.85f, 0.28f, 1.85f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.28f, 0.0f, 1.48f, 0.24f, 1.48f, VK_TEX_STONE, kImpBlueStoneHi);
    const float y = 0.52f;
    // 3 tripod legs
    for (int i = 0; i < 3; ++i) {
        const float ang = (float)i * (2.0f * PI / 3.0f);
        const Vector3 bot = {origin.x + cosf(ang) * 0.42f, origin.y + y, origin.z + sinf(ang) * 0.42f};
        const Vector3 top = {origin.x + cosf(ang) * 0.30f, origin.y + y + 0.58f, origin.z + sinf(ang) * 0.30f};
        VillageBake_EmitCylinderEx(bot, top, 0.08f, 0.09f, 8, ImpTint(bronze));
    }
    // Rounded cauldron belly, rim, flanking ear-handles (tai đỉnh), and lid
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + y + 0.78f, origin.z}, 0.52f, 8, 12, ImpTint(bronze));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + y + 1.12f, origin.z}, 0.50f, 0.46f, 0.14f, 14, ImpTint(bronzeHi));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + y + 1.26f, origin.z}, 0.18f, 0.44f, 0.26f, 12, ImpTint(bronze));
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + y + 1.56f, origin.z}, 0.12f, 6, 8, ImpTint(kImpGold));
    for (int s = -1; s <= 1; s += 2) {
        VillageBake_EmitCylinderEx((Vector3){origin.x + (float)s * 0.50f, origin.y + y + 0.92f, origin.z},
                                   (Vector3){origin.x + (float)s * 0.58f, origin.y + y + 1.38f, origin.z},
                                   0.055f, 0.055f, 8, ImpTint(bronzeHi));
    }
}

void ImperialKit_DrawSpiritPillar(Vector3 origin, float height)
{
    // Traditional Vietnamese Trụ Biểu (imperial ceremonial pillar with lotus cap & finial)
    const float h = fmaxf(height, 3.2f);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.25f, 0.45f, 1.25f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.45f, 0.0f, 0.98f, 0.28f, 0.98f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.73f, 0.0f, 0.64f, h - 1.35f, 0.64f, VK_TEX_STONE, kImpBlueStoneHi);
    // Flared capital & gilded lotus/nghê finial
    const float capY = h - 0.62f;
    ImpBox(origin, 1.0f, 0.0f, 0.0f, capY, 0.0f, 0.94f, 0.24f, 0.94f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, capY + 0.24f, 0.0f, 0.78f, 0.18f, 0.78f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + capY + 0.62f, origin.z}, 0.26f, 7, 8, ImpTint(kImpBlueStoneHi));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + capY + 0.78f, origin.z}, 0.04f, 0.14f, 0.28f, 8, ImpTint(kImpGold));
}

static float ImpHash01(unsigned int s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

void ImperialKit_DrawSacredTree(Vector3 origin, float scale, unsigned int seed)
{
    // Ancient Lam Kinh ironwood/banyan grove tree (baked into VillageScene for shadow & distant silhouette)
    const float sc = fmaxf(scale, 0.6f);
    const Color bark = {76, 58, 44, 255};
    const Color leafDark = {46, 84, 44, 255};
    const Color leafMid  = {64, 108, 52, 255};
    const Color leafHi   = {86, 128, 62, 255};
    const float trunkH = (4.6f + 1.4f * ImpHash01(seed + 1u)) * sc;
    const float baseR = 0.42f * sc;
    // Root buttress flares & tapered trunk
    for (int r = 0; r < 4; ++r) {
        const float ang = (float)r * (PI * 0.5f) + ImpHash01(seed + 10u + (unsigned int)r) * 0.6f;
        VillageBake_EmitCylinderEx(
            (Vector3){origin.x + cosf(ang) * baseR * 1.45f, origin.y - 0.25f, origin.z + sinf(ang) * baseR * 1.45f},
            (Vector3){origin.x, origin.y + trunkH * 0.35f, origin.z},
            baseR * 0.42f, baseR * 0.24f, 6, ImpTint(bark));
    }
    VillageBake_EmitCylinderEx((Vector3){origin.x, origin.y - 0.25f, origin.z},
                               (Vector3){origin.x, origin.y + trunkH, origin.z},
                               baseR, baseR * 0.52f, 8, ImpTint(bark));
    // Spreading main boughs + layered rich foliage clusters
    const int boughs = 5;
    for (int i = 0; i < boughs; ++i) {
        const float ang = (float)i * (2.0f * PI / (float)boughs) + ImpHash01(seed + 30u + (unsigned int)i) * 0.55f;
        const float reach = (2.1f + 1.1f * ImpHash01(seed + 50u + (unsigned int)i)) * sc;
        const float lift  = (1.6f + 0.9f * ImpHash01(seed + 70u + (unsigned int)i)) * sc;
        const Vector3 bStart = {origin.x, origin.y + trunkH * 0.80f, origin.z};
        const Vector3 bEnd   = {origin.x + cosf(ang) * reach, origin.y + trunkH + lift, origin.z + sinf(ang) * reach};
        VillageBake_EmitCylinderEx(bStart, bEnd, baseR * 0.36f, baseR * 0.14f, 6, ImpTint(bark));
        const Color col = (i % 3 == 0) ? leafDark : (i % 3 == 1) ? leafMid : leafHi;
        VillageBake_EmitSphereEx(bEnd, (1.65f + 0.45f * ImpHash01(seed + 90u + (unsigned int)i)) * sc, 6, 8, ImpTint(col));
    }
    // Central high crown
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + trunkH + 2.35f * sc, origin.z}, 2.25f * sc, 7, 9, ImpTint(leafHi));
}

// ============================================================================
// 2. Complete Historical / Archaeological Lam Kinh Structures
// ============================================================================

void ImperialKit_DrawCitadelWall(Vector3 a, Vector3 b, float baseY, float height, bool withBastions)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.5f) return;
    const Vector3 mid = {0.5f * (a.x + b.x), baseY, 0.5f * (a.z + b.z)};
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // 1. Stepped Thanh Hóa bluestone plinth (móng đá tảng)
    ImpBox(mid, cosY, sinY, 0.0f, -0.40f, 0.0f, len, 0.92f, 1.56f, VK_TEX_STONE, kImpBlueStoneDark);
    // 2. Main Hậu Lê terracotta-brick wall body (tường gạch vồ)
    ImpBox(mid, cosY, sinY, 0.0f, 0.52f, 0.0f, len, height - 0.85f, 1.16f, VK_TEX_BRICK_BOND, kImpBrick);
    // 3. Projecting stone cornice & tiled coping ridge (mái tường)
    const float topY = height - 0.33f;
    ImpBox(mid, cosY, sinY, 0.0f, topY, 0.0f, len + 0.12f, 0.20f, 1.38f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(mid, cosY, sinY, 0.0f, topY + 0.20f, 0.0f, len + 0.06f, 0.16f, 1.24f, VK_TEX_TILE, kImpTile);

    // 4. Buttress piers & crenellation merlons (trụ tường & lỗ châu mai) every ~9m
    const int piers = (int)Clamp(floorf(len / 9.0f), 1.0f, 24.0f);
    for (int i = 0; i <= piers; ++i) {
        const float px = -len * 0.5f + ((float)i / (float)piers) * len;
        ImpBox(mid, cosY, sinY, px, -0.35f, 0.0f, 1.45f, height + 0.18f, 1.55f, VK_TEX_BRICK_BOND, kImpBrickDark);
        ImpBox(mid, cosY, sinY, px, height - 0.17f, 0.0f, 1.62f, 0.22f, 1.72f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    if (withBastions) {
        for (int end = -1; end <= 1; end += 2) {
            const float bx = (float)end * (len * 0.5f);
            ImpBox(mid, cosY, sinY, bx, -0.40f, 0.0f, 3.2f, height + 0.55f, 3.2f, VK_TEX_STONE, kImpBlueStone);
            ImpBox(mid, cosY, sinY, bx, height + 0.15f, 0.0f, 3.5f, 0.24f, 3.5f, VK_TEX_STONE, kImpBlueStoneHi);
        }
    }
}

void ImperialKit_DrawCitadelWallGrounded(Vector3 a, Vector3 b, float height, bool withBastions,
                                         ImperialGroundHeightFn groundFn, void *groundCtx)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.5f) return;
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int bays = (int)Clamp(ceilf(len / 9.5f), 1.0f, 32.0f);
    const float bayLen = len / (float)bays;

    for (int i = 0; i < bays; ++i) {
        const float t0 = (float)i / (float)bays;
        const float t1 = (float)(i + 1) / (float)bays;
        const float tm = 0.5f * (t0 + t1);
        const float mx = Lerp(a.x, b.x, tm);
        const float mz = Lerp(a.z, b.z, tm);
        const float gy = groundFn ? groundFn(mx, mz, groundCtx) : a.y;
        const Vector3 mid = {mx, gy, mz};

        // Deep bluestone plinth extending 1.8m underground so slopes never expose floating edges
        ImpBox(mid, cosY, sinY, 0.0f, -1.80f, 0.0f, bayLen + 0.18f, 2.42f, 1.62f, VK_TEX_STONE, kImpBlueStoneDark);
        // Main brick wall body (gạch vồ)
        ImpBox(mid, cosY, sinY, 0.0f, 0.62f, 0.0f, bayLen + 0.12f, height - 0.90f, 1.18f, VK_TEX_BRICK_BOND, kImpBrick);
        // Stone cornice & tiled coping ridge
        const float topY = height - 0.28f;
        ImpBox(mid, cosY, sinY, 0.0f, topY, 0.0f, bayLen + 0.16f, 0.20f, 1.42f, VK_TEX_STONE, kImpBlueStone);
        ImpBox(mid, cosY, sinY, 0.0f, topY + 0.20f, 0.0f, bayLen + 0.12f, 0.16f, 1.26f, VK_TEX_TILE, kImpTile);

        // Buttress pier at bay joint
        const float px = Lerp(a.x, b.x, t0);
        const float pz = Lerp(a.z, b.z, t0);
        const float pgy = groundFn ? groundFn(px, pz, groundCtx) : a.y;
        const Vector3 pMid = {px, pgy, pz};
        ImpBox(pMid, cosY, sinY, 0.0f, -1.80f, 0.0f, 1.48f, height + 2.00f, 1.66f, VK_TEX_BRICK_BOND, kImpBrickDark);
        ImpBox(pMid, cosY, sinY, 0.0f, height + 0.20f, 0.0f, 1.66f, 0.22f, 1.82f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    if (withBastions) {
        for (int end = 0; end < 2; ++end) {
            const Vector3 ep = (end == 0) ? a : b;
            const float egy = groundFn ? groundFn(ep.x, ep.z, groundCtx) : ep.y;
            const Vector3 bm = {ep.x, egy, ep.z};
            ImpBox(bm, cosY, sinY, 0.0f, -1.80f, 0.0f, 3.4f, height + 2.40f, 3.4f, VK_TEX_STONE, kImpBlueStone);
            ImpBox(bm, cosY, sinY, 0.0f, height + 0.60f, 0.0f, 3.7f, 0.26f, 3.7f, VK_TEX_STONE, kImpBlueStoneHi);
        }
    }
}

void ImperialKit_DrawArchedBridge(Vector3 center, float yawDeg, float length, float width,
                                  float archHeight, float waterY)
{
    // Cầu Bạch (Tiên Loan Kiều): true curved arch ("mặt cầu uốn cong hình cánh cung")
    // + "thượng gia hạ kiều" covered roof following the arch + stone river piers!
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float halfL = length * 0.5f;
    const float halfW = width * 0.5f;
    const MapBridge deck = MapBridge_Arched(center, yawDeg, length, width, archHeight, waterY);
    const float baseY = deck.start.y - center.y;
    VillageKit_DrawBridgeDeck(&deck, kImpLimWoodLight);

    // Stone abutments at both riverbanks
    ImpBox(center, cosY, sinY, 0.0f, waterY - 1.65f - center.y, -halfL - 1.4f, width + 1.6f, 2.75f, 3.2f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(center, cosY, sinY, 0.0f, waterY - 1.65f - center.y,  halfL + 1.4f, width + 1.6f, 2.75f, 3.2f, VK_TEX_STONE, kImpBlueStone);

    // 3 pairs of stone river piers standing in Sông Ngọc
    for (int p = -1; p <= 1; ++p) {
        const float pz = (float)p * (length * 0.27f);
        const float t = (pz + halfL) / length;
        const float archY = baseY + archHeight * 4.0f * t * (1.0f - t);
        const float pierH = (center.y + archY) - (waterY - 1.6f);
        ImpBox(center, cosY, sinY, -halfW + 0.35f, waterY - 1.6f - center.y, pz, 0.85f, pierH, 1.35f, VK_TEX_STONE, kImpBlueStoneDark);
        ImpBox(center, cosY, sinY,  halfW - 0.35f, waterY - 1.6f - center.y, pz, 0.85f, pierH, 1.35f, VK_TEX_STONE, kImpBlueStoneDark);
    }

    // Segmented parabolic arched deck, red railings (lan can con tiện), columns & curved tiled roof
    const int segs = MAP_BRIDGE_SPANS;
    const float roofClear = 2.75f;
    for (int i = 0; i < segs; ++i) {
        const float t0 = (float)i / (float)segs;
        const float t1 = (float)(i + 1) / (float)segs;
        const float z0 = -halfL + t0 * length;
        const float z1 = -halfL + t1 * length;
        const float y0 = MapBridge_Height(&deck, i) - center.y;
        const float y1 = MapBridge_Height(&deck, i + 1) - center.y;

        // Arched side stringers
        ImpPost(center, cosY, sinY, (Vector3){-halfW, y0 - 0.25f, z0}, (Vector3){-halfW, y1 - 0.25f, z1}, 0.14f, 0.14f, kImpLimWood);
        ImpPost(center, cosY, sinY, (Vector3){ halfW, y0 - 0.25f, z0}, (Vector3){ halfW, y1 - 0.25f, z1}, 0.14f, 0.14f, kImpLimWood);

        // Carved vermilion railings (lan can con tiện)
        for (int side = -1; side <= 1; side += 2) {
            const float rx = (float)side * (halfW - 0.18f);
            ImpPost(center, cosY, sinY, (Vector3){rx, y0 + 0.82f, z0}, (Vector3){rx, y1 + 0.82f, z1}, 0.065f, 0.065f, kImpVermilion);
            ImpPost(center, cosY, sinY, (Vector3){rx, y0 + 0.26f, z0}, (Vector3){rx, y1 + 0.26f, z1}, 0.05f, 0.05f, kImpVermilion);
            // Balusters (con tiện)
            for (int b = 0; b < 3; ++b) {
                const float bt = ((float)b + 0.5f) / 3.0f;
                const float bz = Lerp(z0, z1, bt);
                const float by = Lerp(y0, y1, bt);
                ImpPost(center, cosY, sinY, (Vector3){rx, by + 0.05f, bz}, (Vector3){rx, by + 0.82f, bz}, 0.032f, 0.032f, kImpGold);
            }
            // Bridge roof column at segment joints
            ImpPost(center, cosY, sinY, (Vector3){rx, y0, z0}, (Vector3){rx, y0 + roofClear, z0}, 0.11f, 0.10f, kImpVermilion);
        }
        // Overhead tie-beam & segmented curved roof slope following the arch
        ImpPost(center, cosY, sinY, (Vector3){-halfW + 0.18f, y0 + roofClear - 0.12f, z0},
                (Vector3){ halfW - 0.18f, y0 + roofClear - 0.12f, z0}, 0.09f, 0.09f, kImpLimWood);

        // Match tile scale across spans and fold the fascia down over the rafters.
        const float eaveX = halfW + 0.92f;
        const float ridgeH = 1.38f;
        const Vector3 r0 = ImpLocalToWorld(center, cosY, sinY, (Vector3){0,y0+roofClear+ridgeH,z0});
        const Vector3 r1 = ImpLocalToWorld(center, cosY, sinY, (Vector3){0,y1+roofClear+ridgeH,z1});
        for (int side = -1; side <= 1; side += 2) {
            const Vector3 e0 = ImpLocalToWorld(center,cosY,sinY,(Vector3){side*eaveX,y0+roofClear-0.10f,z0});
            const Vector3 e1 = ImpLocalToWorld(center,cosY,sinY,(Vector3){side*eaveX,y1+roofClear-0.10f,z1});
            VillageKit_DrawTileSlope(side > 0 ? e1 : e0,side > 0 ? e0 : e1,
                                     side > 0 ? r1 : r0,side > 0 ? r0 : r1,
                                     0,0.26f,0.18f,kImpCorridorSlope,kImpLimWoodLight);
            const float rx = side*(halfW-0.18f);
            ImpPost(center,cosY,sinY,(Vector3){rx,y0+roofClear-0.21f,z0},
                    (Vector3){rx,y1+roofClear-0.21f,z1},0.11f,0.11f,kImpLimWood);
            ImpPost(center,cosY,sinY,(Vector3){rx,y0+roofClear-0.66f,z0},
                    (Vector3){side*(eaveX-0.12f),y0+roofClear-0.24f,z0},0.09f,0.074f,kImpLimWoodLight);
        }
        ImpPost(center, cosY, sinY, (Vector3){0.0f, y0 + roofClear + ridgeH, z0},
                (Vector3){0.0f, y1 + roofClear + ridgeH, z1}, 0.11f, 0.11f, kImpRidge);
    }
    // End columns, decorative wooden gable tympanums (đầu hồi), ridge finials & entry lanterns
    for (int end = -1; end <= 1; end += 2) {
        const float ez = (float)end * halfL;
        for (int side = -1; side <= 1; side += 2) {
            ImpPost(center, cosY, sinY, (Vector3){(float)side * (halfW - 0.18f), baseY, ez},
                    (Vector3){(float)side * (halfW - 0.18f), baseY + roofClear, ez}, 0.12f, 0.11f, kImpVermilion);
        }
        // Overhead carved portal beam & gable tympanum closing the roof ends
        ImpBox(center, cosY, sinY, 0.0f, baseY + roofClear - 0.24f, ez, width + 0.6f, 0.34f, 0.22f, VK_TEX_PLANK, kImpVermilion);
        ImpBox(center, cosY, sinY, 0.0f, baseY + roofClear + 0.10f, ez, width * 0.72f, 0.56f, 0.18f, VK_TEX_PLANK, kImpLimWood);
        ImpBox(center, cosY, sinY, 0.0f, baseY + roofClear + 0.66f, ez, width * 0.36f, 0.52f, 0.16f, VK_TEX_PLANK, kImpGold);
        // Upturned ridge finial (kìm nóc)
        ImpPost(center, cosY, sinY, (Vector3){0.0f, baseY + roofClear + 1.38f, ez},
                (Vector3){0.0f, baseY + roofClear + 1.92f, ez + (float)end * 0.26f}, 0.12f, 0.05f, kImpGold);
        // Entry lanterns
        VillageKit_DrawStoneLantern(ImpLocalToWorld(center, cosY, sinY, (Vector3){-halfW - 0.9f, baseY - 0.1f, ez + (float)end * 1.8f}));
        VillageKit_DrawStoneLantern(ImpLocalToWorld(center, cosY, sinY, (Vector3){ halfW + 0.9f, baseY - 0.1f, ez + (float)end * 1.8f}));
    }
}

// Stepped bracket arms carry the purlin beyond the column line.
static void ImpBracket(Vector3 o, float c, float s, float x, float y, float z, float side)
{
    ImpBox(o,c,s,x,y-0.45f,z,0.61f,0.16f,0.60f,VK_TEX_PLANK,kImpLimWoodLight);
    ImpBox(o,c,s,x,y-0.29f,z+side*0.14f,0.96f,0.17f,0.74f,VK_TEX_PLANK,kImpVermilion);
    ImpBox(o,c,s,x,y-0.12f,z+side*0.34f,0.35f,0.22f,1.22f,VK_TEX_PLANK,kImpLimWoodLight);
    ImpPost(o,c,s,(Vector3){x,y-0.79f,z},(Vector3){x,y-0.11f,z+side*0.87f},
            0.103f,0.075f,kImpLimWoodLight);
}

// A sequence of measured bay widths, centered on the local X axis. Both
// open galleries and enclosed halls share the post, beam and door grid.
void ImperialKit_DrawTimberFrame(Vector3 origin, float yawDeg, const ImperialFrameSpec *spec)
{
    if (!spec || !spec->widths || spec->bays < 1 || spec->bays > 64 ||
        spec->rows < 2 || spec->rows > 12 || !(spec->depth > 1.25f && spec->height > 1)) return;
    const float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    float width = 0;
    for (int i = 0; i < spec->bays; ++i) {
        if (!(spec->widths[i] > 0.6f)) return;
        width += spec->widths[i];
    }
    const float h = spec->height, d = spec->depth, r = Clamp(spec->radius,0.14f,0.43f);
    float x = -width*0.5f;
    for (int i = 0; i <= spec->bays; ++i) {
        for (int j = 0; j < spec->rows; ++j) {
            const float z = d*((float)j/(spec->rows-1)-0.5f);
            const bool outer = j == 0 || j == spec->rows-1;
            const Vector3 foot = ImpLocalToWorld(origin,c,s,(Vector3){x,0,z});
            ImperialKit_DrawLotusColumn(foot,h,outer ? r*0.86f : r,outer);
            if (outer) ImpBracket(origin,c,s,x,h,z,j ? 1 : -1);
        }
        ImpBox(origin,c,s,x,h-0.18f,0,0.29f,0.32f,d+1.3f,VK_TEX_PLANK,kImpLimWood);
        if (i == spec->bays) break;
        const float bay = spec->widths[i];
        if (spec->doors) {
            const Vector3 door = ImpLocalToWorld(origin,c,s,(Vector3){x+0.5f*bay,0,d*0.5f-1.25f});
            ImperialKit_DrawLatticeDoorBay(door,yawDeg,bay,h-0.46f,spec->openCenter && i == spec->bays/2);
        }
        x += bay;
    }
    for (int j = 0; j < spec->rows; ++j) {
        const float z = d*((float)j/(spec->rows-1)-0.5f);
        ImpBox(origin,c,s,0,h-0.30f,z,width+1.25f,0.33f,0.29f,VK_TEX_PLANK,kImpVermilion);
    }
    // Purlin seats and projecting ties close the gap to the sloped soffit.
    for (int side = -1; side <= 1; side += 2)
        ImpBox(origin,c,s,0,h-0.02f,side*d*0.5f,width+0.56f,0.36f,0.30f,VK_TEX_LACQUER,kImpLimWoodLight);
    if (spec->doors) {
        ImpBox(origin,c,s,0,h-0.52f,d*0.5f-1.25f,width,0.58f,0.31f,VK_TEX_PLANK,kImpLimWoodLight);
        for (int side = -1; side <= 1; side += 2)
            ImpBox(origin,c,s,side*(width*0.5f-0.04f),0,-0.62f,0.23f,h,d-1.25f,VK_TEX_BRICK_BOND,kImpBrick);
    }
    if (spec->backWall)
        ImpBox(origin,c,s,0,0,-d*0.5f,width,h,0.24f,VK_TEX_BRICK_BOND,kImpBrick);
}

void ImperialKit_DrawNgoMonGate(Vector3 origin, float yawDeg)
{
    const float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    VillageKit_DrawAncientPaving(origin,yawDeg,14.4f,11,VK_PAVING_FIRED_SQUARE,613u);
    static const float bays[] = {3.5f,4.6f,3.5f};
    const ImperialFrameSpec frame = {bays,3,4,8.8f,5.05f,0.39f,false,false,false};
    ImperialKit_DrawTimberFrame(ImpLocalToWorld(origin,c,s,(Vector3){0,0.05f,0}),yawDeg,&frame);
    // Framed pierced frieze above the three portals.
    for (int side = -1; side <= 1; side += 2) {
        const float z = side*4.46f;
        for (int j = 0; j < 2; ++j)
            ImpBox(origin,c,s,0,4.09f+j*0.53f,z,11.65f,0.105f,0.18f,VK_TEX_LACQUER,kImpLimWoodLight);
        for (int i = -15; i <= 15; ++i) {
            const float x = i*0.36f;
            for (int j = -1; j <= 1; j += 2) {
                const Vector3 mid = {x+0.18f*j,4.41f,z};
                ImpPost(origin,c,s,(Vector3){x,4.19f,z},mid,0.025f,0.025f,kImpLimWoodLight);
                ImpPost(origin,c,s,mid,(Vector3){x,4.64f,z},0.025f,0.025f,kImpGold);
            }
        }
    }
    // Open paired doors folded along the jambs. No continuous stone podium
    // across the two smaller passages.
    for (int i = -1; i <= 1; ++i) {
        const float x = 4.05f*i, clear = i ? 2.74f : 3.60f;
        ImpBox(origin,c,s,x,3.86f,0,clear+0.48f,0.56f,0.43f,VK_TEX_PLANK,kImpVermilion);
        ImpBox(origin,c,s,x,3.83f,0.22f,clear+0.51f,0.065f,0.08f,VK_TEX_PLANK,kImpGold);
        for (int side = -1; side <= 1; side += 2) {
            const float jamb = x+side*(clear*0.5f+0.08f);
            ImpBox(origin,c,s,jamb,0.06f,0,0.16f,3.83f,0.38f,VK_TEX_PLANK,kImpLimWoodLight);
            ImpBox(origin,c,s,jamb,0.12f,-clear*0.25f,0.13f,3.65f,clear*0.5f,VK_TEX_PLANK,kImpVermilion);
            for (int k = 0; k < 3; ++k)
                ImpBox(origin,c,s,jamb,0.49f+k*1.35f,-clear*0.25f,0.18f,0.11f,clear*0.49f,VK_TEX_PLANK,kImpGold);
        }
    }
    for (int side = -1; side <= 1; side += 2) {
        ImpBox(origin,c,s,side*6.6f,0,0,1.6f,4.7f,8.9f,VK_TEX_BRICK_BOND,kImpBrick);
        ImpBox(origin,c,s,side*6.6f,0,0,1.72f,0.55f,9.15f,VK_TEX_STONE,kImpBlueStoneHi);
        ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin,c,s,(Vector3){side*2.45f,0,7.25f}),yawDeg,IMP_STATUE_NGHE);
    }
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin,c,s,(Vector3){0,5.10f,0}),
                                 yawDeg,16.4f,12.6f,3.5f,true,true);
}

void ImperialKit_DrawCorridorHall(Vector3 origin, float yawDeg, float length, float depth)
{
    if (!(length >= 3 && depth >= 2)) return;
    const float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    const float span = length-1.0f;
    const float end = fminf(2.5f,span*0.30f);
    const int middle = (int)Clamp(roundf((span-2*end)/4),1,62);
    float bays[64] = {end};
    for (int i = 1; i <= middle; ++i) bays[i] = (span-2*end)/middle;
    bays[middle+1] = end;
    ImpBox(origin,c,s,0,0,0,length,0.49f,depth,VK_TEX_BRICK_BOND,kImpBrick);
    ImpBox(origin,c,s,0,0.49f,0,length+0.12f,0.12f,depth+0.12f,VK_TEX_STONE,kImpBlueStoneHi);
    const ImperialFrameSpec frame = {bays,middle+2,2,depth-1.25f,3.35f,0.23f,false,false,true};
    ImperialKit_DrawTimberFrame(ImpLocalToWorld(origin,c,s,(Vector3){0,0.61f,0}),yawDeg,&frame);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin,c,s,(Vector3){0,3.96f,0}),
                                 yawDeg,length+2.2f,depth+2.4f,0.30f*depth+0.52f,false,false);
}

void ImperialKit_DrawChinhDienLamKinh(Vector3 origin, float yawDeg, bool withRepairScaffolding)
{
    const float cosY = cosf(yawDeg*DEG2RAD), sinY = sinf(yawDeg*DEG2RAD);
    const float floorY = 1.80f;
    ImpBox(origin,cosY,sinY,0,0,0,38.0f,0.31f,46.0f,VK_TEX_STONE,kImpBlueStoneDark);
    ImpBox(origin,cosY,sinY,0,0.31f,0,37.8f,1.30f,45.8f,VK_TEX_BRICK_BOND,kImpBrick);
    ImpBox(origin,cosY,sinY,0,1.61f,0,38.0f,0.19f,46.0f,VK_TEX_STONE,kImpBlueStoneHi);
    VillageKit_DrawAncientPaving(ImpLocalToWorld(origin,cosY,sinY,(Vector3){0,floorY-0.04f,0}),
                                 yawDeg,37.6f,45.6f,VK_PAVING_FIRED_SQUARE,651u);
    for (int i = -1; i <= 1; ++i) {
        const Vector3 foot = ImpLocalToWorld(origin,cosY,sinY,(Vector3){i*11.0f,0,27.2f});
        ImperialKit_DrawDragonStairs(foot,yawDeg,i ? 3.6f : 7.6f,floorY,4.2f,9);
    }

    // Excavated clear bay sequence. Depth subdivisions and roof heights
    // are interpretive. The two cross halls share the same frame.
    static const float cross[] = {2,3.5f,5,5,5,5,5,3.5f,2};
    static const float waist[] = {2,3.5f,5,3.5f,2};
    for (int side = -1; side <= 1; side += 2) {
        const float z = side*15.5f;
        const ImperialFrameSpec frame = {cross,9,5,12.5f,5.12f,0.36f,side>0,true,side<0};
        ImperialKit_DrawTimberFrame(ImpLocalToWorld(origin,cosY,sinY,(Vector3){0,floorY,z}),yawDeg,&frame);
        ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin,cosY,sinY,(Vector3){0,floorY+5.12f,z}),
                                     yawDeg,40.4f,16.6f,5.15f,false,true);
    }
    const ImperialFrameSpec connector = {waist,5,3,14.0f,5.45f,0.35f,false,false,false};
    ImperialKit_DrawTimberFrame(ImpLocalToWorld(origin,cosY,sinY,(Vector3){0,floorY,0}),yawDeg,&connector);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin,cosY,sinY,(Vector3){0,floorY+5.45f,0}),
                                 yawDeg,18.8f,23.0f,4.7f,false,true);
    ImpBox(origin,cosY,sinY,0,floorY,0,5.4f,0.42f,4.2f,VK_TEX_PLANK,kImpVermilion);
    ImpBox(origin,cosY,sinY,0,floorY+0.42f,-0.5f,2.2f,1.85f,1.4f,VK_TEX_PLANK,kImpGold);
    ImpBox(origin,cosY,sinY,0,floorY+0.42f,1.6f,3.2f,1.05f,1.0f,VK_TEX_PLANK,kImpVermilion);

    // 6. Ep 6 Sec 4: Side-corridor bamboo roof repair scaffolding & stacked lim beams (Liên's work site)
    if (withRepairScaffolding) {
        const Color bamboo = {112, 132, 66, 255};
        for (int i = 0; i < 4; ++i) {
            const float sz = 12.0f + (float)i * 3.6f;
            ImpPost(origin, cosY, sinY, (Vector3){20.8f, 0.0f, sz}, (Vector3){20.8f, 5.4f, sz}, 0.06f, 0.055f, bamboo);
            ImpPost(origin, cosY, sinY, (Vector3){22.2f, 0.0f, sz}, (Vector3){22.2f, 5.4f, sz}, 0.06f, 0.055f, bamboo);
            ImpPost(origin, cosY, sinY, (Vector3){20.8f, 3.2f, sz}, (Vector3){22.2f, 3.2f, sz}, 0.05f, 0.05f, bamboo);
        }
        ImpPost(origin, cosY, sinY, (Vector3){20.8f, 3.2f, 11.5f}, (Vector3){20.8f, 3.2f, 23.4f}, 0.055f, 0.055f, bamboo);
        ImpPost(origin, cosY, sinY, (Vector3){22.2f, 3.2f, 11.5f}, (Vector3){22.2f, 3.2f, 23.4f}, 0.055f, 0.055f, bamboo);
        for (int b = 0; b < 3; ++b) {
            ImpPost(origin, cosY, sinY, (Vector3){23.0f + (float)b * 0.56f, 0.22f, 15.0f},
                    (Vector3){23.0f + (float)b * 0.56f, 0.22f, 20.5f}, 0.22f, 0.22f, kImpLimWood);
        }
    }
}

void ImperialKit_DrawThaiMieuHall(Vector3 origin, float yawDeg)
{
    const float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    // Representative foundation within the excavated size range.
    ImpBox(origin,c,s,0,0,0,13.6f,0.79f,10.6f,VK_TEX_BRICK_BOND,kImpBrick);
    ImpBox(origin,c,s,0,0.79f,0,13.72f,0.16f,10.72f,VK_TEX_STONE,kImpBlueStoneHi);
    VillageKit_DrawAncientPaving(ImpLocalToWorld(origin,c,s,(Vector3){0,0,8.14f}),
                                 yawDeg,11.8f,5.6f,VK_PAVING_FIRED_DIAGONAL,691u);
    ImperialKit_DrawDragonStairs(ImpLocalToWorld(origin,c,s,(Vector3){0,0,7.5f}),yawDeg,3.2f,0.95f,2.2f,5);
    static const float bays[] = {3.8f,4.4f,3.8f};
    const ImperialFrameSpec frame = {bays,3,4,8.7f,3.7f,0.26f,true,false,true};
    ImperialKit_DrawTimberFrame(ImpLocalToWorld(origin,c,s,(Vector3){0,0.95f,0}),yawDeg,&frame);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin,c,s,(Vector3){0,4.65f,0}),
                                 yawDeg,15.8f,12.7f,3.65f,false,false);
}

void ImperialKit_DrawVinhLang(Vector3 origin, float yawDeg)
{
    // Historical Vĩnh Lăng (tomb of King Lê Thái Tổ) + Đường Thần Đạo statues + Nhà Bia Vĩnh Lăng (Bia Rùa)
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // 1. Stepped bluestone-retained square tumulus with gentle tiered earthen mound (NOT a sharp cube)
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, -4.5f, 11.4f, 0.65f, 11.4f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, cosY, sinY, 0.0f, 0.65f, -4.5f, 10.6f, 0.22f, 10.6f, VK_TEX_STONE, kImpBlueStoneHi);
    // Gentle stepped grass mound
    ImpBox(origin, cosY, sinY, 0.0f, 0.87f, -4.5f, 9.4f, 0.45f, 9.4f, VK_TEX_EARTH, kImpTurf);
    ImpBox(origin, cosY, sinY, 0.0f, 1.32f, -4.5f, 7.6f, 0.42f, 7.6f, VK_TEX_EARTH, kImpTurf);
    ImpBox(origin, cosY, sinY, 0.0f, 1.74f, -4.5f, 5.4f, 0.30f, 5.4f, VK_TEX_EARTH, kImpTurf);

    // Front ceremonial altar (bàn thờ đá) & stone incense urn
    VillageKit_DrawAncientPaving(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.0f, 10.5f}),
                                 yawDeg, 11.0f, 18.0f, VK_PAVING_DINH_FLAGSTONE, 711u);
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, 2.6f, 2.4f, 0.88f, 1.15f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, 0.0f, 0.88f, 2.6f, 2.6f, 0.14f, 1.32f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageBake_EmitCylinder(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.02f, 2.6f}),
                             0.24f, 0.18f, 0.32f, 12, ImpTint(kImpBlueStoneDark));

    // 2. Đường Thần Đạo — 4 historical pairs of stone statues + Trụ Biểu spirit gate pillars
    static const ImperialStatueKind kRowKinds[4] = {
        IMP_STATUE_MANDARIN, IMP_STATUE_HORSE, IMP_STATUE_ELEPHANT, IMP_STATUE_TIGER
    };
    for (int row = 0; row < 4; ++row) {
        const float sz = 5.4f + (float)row * 3.4f;
        ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-4.2f, 0.0f, sz}), yawDeg + 90.0f, kRowKinds[row]);
        ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 4.2f, 0.0f, sz}), yawDeg - 90.0f, kRowKinds[row]);
    }
    ImperialKit_DrawSpiritPillar(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-4.8f, 0.0f, 19.6f}), 4.6f);
    ImperialKit_DrawSpiritPillar(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 4.8f, 0.0f, 19.6f}), 4.6f);
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-2.8f, 0.0f, 2.6f}));
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 2.8f, 0.0f, 2.6f}));

    // 3. Nhà Bia Vĩnh Lăng (2-tiered imperial stele pavilion housing Bia Vĩnh Lăng on a sculpted stone tortoise!)
    const Vector3 biaBase = ImpLocalToWorld(origin, cosY, sinY, (Vector3){13.5f, 0.0f, 11.5f});
    ImpBox(biaBase, cosY, sinY, 0.0f, 0.0f, 0.0f, 7.6f, 0.62f, 7.6f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(biaBase, cosY, sinY, 0.0f, 0.62f, 0.0f, 7.4f, 0.12f, 7.4f, VK_TEX_STONE, kImpBlueStoneHi);
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            ImperialKit_DrawLotusColumn(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){(float)ix * 2.6f, 0.74f, (float)iz * 2.6f}),
                                        3.8f, 0.22f, true);
        }
    }
    // Sculpted stone tortoise (Rùa đá) + massive Bia Vĩnh Lăng (2.79m tall x 1.94m wide!)
    const float ty = 0.74f;
    VillageBake_EmitSphereEx(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){0.0f, ty + 0.36f, 0.0f}), 1.15f, 7, 10, ImpTint(kImpBlueStoneDark));
    ImpPost(biaBase, cosY, sinY, (Vector3){0.0f, ty + 0.36f, 0.95f}, (Vector3){0.0f, ty + 0.56f, 1.55f}, 0.28f, 0.22f, kImpBlueStone);
    ImpBox(biaBase, cosY, sinY, 0.0f, ty + 0.65f, 0.0f, 1.94f, 2.65f, 0.34f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageBake_EmitCylinder(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){0.0f, ty + 3.22f, 0.0f}),
                             0.96f, 0.96f, 0.26f, 12, ImpTint(kImpBlueStoneHi)); // Rounded stele crown (trán bia)
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){0.0f, 0.74f + 3.8f, 0.0f}),
                                 yawDeg, 9.2f, 9.2f, 3.1f, true, true);
}

void ImperialKit_DrawAncientWell(Vector3 origin, float yawDeg)
{
    // Giếng Cổ Lam Kinh: true octagonal mossy Thanh Hóa bluestone well curb + descending steps + bench
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    VillageKit_DrawAncientPaving(origin, yawDeg, 11.2f, 11.2f, VK_PAVING_DINH_FLAGSTONE, 601u);

    const int sides = 8;
    const float r = 2.35f;
    const float segW = 2.0f * r * tanf(PI / (float)sides) + 0.14f;
    for (int i = 0; i < sides; ++i) {
        const float ang = ((float)i + 0.5f) * (2.0f * PI / (float)sides);
        const float sx = cosf(ang) * r;
        const float sz = sinf(ang) * r;
        const float segYaw = yawDeg - ang * RAD2DEG + 90.0f;
        const float sRad = segYaw * DEG2RAD;
        const Vector3 segPos = ImpLocalToWorld(origin, cosY, sinY, (Vector3){sx, 0.0f, sz});
        // Leave narrow step gap on the -X side (i == 4)
        const float curbH = (i == 4) ? 0.24f : 0.72f;
        ImpBox(segPos, cosf(sRad), sinf(sRad), 0.0f, 0.0f, 0.0f, segW, curbH, 0.58f, VK_TEX_STONE, kImpBlueStone);
        ImpBox(segPos, cosf(sRad), sinf(sRad), 0.0f, curbH, 0.0f, segW + 0.06f, 0.12f, 0.68f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    // Descending mossy bluestone water steps on the west side
    ImpBox(origin, cosY, sinY, -1.65f, -0.14f, 0.0f, 0.72f, 0.22f, 1.35f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, -1.05f, -0.36f, 0.0f, 0.68f, 0.22f, 1.35f, VK_TEX_STONE, kImpBlueStoneDark);
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-3.8f, 0.0f, -3.8f}));
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 3.8f, 0.0f,  3.8f}));
}

void ImperialKit_DrawWardArchway(Vector3 origin, float yawDeg, float clearWidth)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float span = (clearWidth > 2.4f) ? clearWidth : 4.8f;
    const float half = span * 0.5f;
    for (int side = -1; side <= 1; side += 2) {
        const float px = side * half;
        ImpBox(origin, cosY, sinY, px, -0.08f, 0.0f, 0.92f, 0.78f, 0.92f, VK_TEX_STONE, kImpBlueStone);
        ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){px, 0.68f, 0.0f}), 3.85f, 0.19f, true);
        VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){px + side * 0.85f, 0.0f, 0.85f}));
    }
    // Timber crossbeams & carved lacquer ward plaque
    ImpBox(origin, cosY, sinY, 0.0f, 3.68f, 0.0f, span + 1.25f, 0.28f, 0.36f, VK_TEX_PLANK, kImpLimWood);
    ImpBox(origin, cosY, sinY, 0.0f, 4.44f, 0.0f, span + 1.65f, 0.30f, 0.44f, VK_TEX_PLANK, kImpLimWoodLight);
    ImpBox(origin, cosY, sinY, 0.0f, 3.92f, 0.22f, 2.35f, 0.56f, 0.10f, VK_TEX_LACQUER, kImpPlaque);
    ImpBox(origin, cosY, sinY, 0.0f, 4.21f, 0.27f, 2.48f, 0.06f, 0.04f, VK_TEX_PLANK, kImpGold);
    ImpBox(origin, cosY, sinY, 0.0f, 3.90f, 0.27f, 2.48f, 0.06f, 0.04f, VK_TEX_PLANK, kImpGold);
    // Upturned slate-indigo tiled gate roof
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 4.68f, 0.0f}),
                                 yawDeg, span + 2.85f, 2.45f, 1.25f, false, false);
}

void ImperialKit_DrawCargoHall(Vector3 origin, float yawDeg, float width, float depth)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float w = (width > 4.0f) ? width : 11.4f;
    const float d = (depth > 3.5f) ? depth : 6.6f;
    const float h = 3.25f;
    // Raised bluestone loading platform + front ramp apron
    ImpBox(origin, cosY, sinY, 0.0f, -0.10f, 0.0f, w + 1.2f, 0.58f, d + 1.4f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, 0.0f, -0.06f, d * 0.5f + 1.15f, 4.6f, 0.30f, 1.15f, VK_TEX_STONE, kImpBlueStoneHi);
    // Rear & side brick-and-timber walls, open loading front (+Z)
    ImpBox(origin, cosY, sinY, 0.0f, 0.48f, -d * 0.5f + 0.16f, w, h, 0.32f, VK_TEX_BRICK_BOND, kImpBrick);
    for (int side = -1; side <= 1; side += 2) {
        ImpBox(origin, cosY, sinY, side * (w * 0.5f - 0.16f), 0.48f, 0.0f, 0.32f, h, d, VK_TEX_BRICK_BOND, kImpBrickDark);
    }
    // Timber bay columns & open front loading header
    for (int i = 0; i <= 3; ++i) {
        const float cx = -w * 0.46f + (w * 0.92f) * ((float)i / 3.0f);
        ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){cx, 0.48f, d * 0.46f}), h, 0.13f, false);
    }
    ImpBox(origin, cosY, sinY, 0.0f, 0.48f + h - 0.22f, d * 0.46f, w + 0.2f, 0.26f, 0.28f, VK_TEX_PLANK, kImpLimWood);
    // Indigo-tinted cargo awning signboard
    ImpBox(origin, cosY, sinY, 0.0f, 0.48f + h - 0.62f, d * 0.46f + 0.16f, 2.2f, 0.48f, 0.08f, VK_TEX_LACQUER, kImpPlaque);
    // Cargo crates & jars inside open bays
    ImpBox(origin, cosY, sinY, -w * 0.28f, 0.48f, -0.45f, 1.35f, 0.95f, 1.15f, VK_TEX_PLANK, kImpLimWoodLight);
    ImpBox(origin, cosY, sinY, -w * 0.28f, 1.43f, -0.52f, 0.98f, 0.72f, 0.88f, VK_TEX_PLANK, kImpLimWood);
    ImpBox(origin, cosY, sinY,  w * 0.26f, 0.48f, -0.35f, 1.50f, 0.82f, 1.25f, VK_TEX_PLANK, kImpLimWoodLight);
    VillageKit_DrawWaterJar(ImpLocalToWorld(origin, cosY, sinY, (Vector3){w * 0.36f, 0.48f, 1.35f}), 1.05f);
    VillageKit_DrawWaterJar(ImpLocalToWorld(origin, cosY, sinY, (Vector3){w * 0.22f, 0.48f, 1.55f}), 0.92f);
    // Hipped slate-indigo tiled roof
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.48f + h, 0.0f}),
                                 yawDeg, w + 1.8f, d + 2.2f, 2.15f, false, false);
}
